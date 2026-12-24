# modules/capture —— 采集与每帧循环（核心）

> 上层：[../README.md](../README.md) ｜ 架构：[../../../docs/src_architecture_overview.md](../../../docs/src_architecture_overview.md)

## 职责

对应 sserver 的 `modules/capture`，但职责更重：本目录不仅是「把帧取进来」，还承担**整个程序的每帧调度中枢和事件状态机**（原 Motion 项目里这些就在 `camera.cpp`）。

**全项目约 60% 的阅读量在这个目录**，看懂 `camera.cpp::handler()` 就等于看懂了程序。

## 文件清单

| 文件 | 类 / 函数 | 职责 |
| --- | --- | --- |
| `camera.hpp/.cpp` | `cls_camera` | 每帧循环、事件状态机、环形缓冲、存图/录像调度、按需压帧、帧率对齐、重连 |
| `video_v4l2.hpp/.cpp` | `cls_v4l2cam` | V4L2 mmap 采集：`open / next / close / width / height / frame_size` |
| `video_convert.hpp/.cpp` | `conv_*` 4 个函数 | YUYV / MJPG / YU12 → YUV420P，以及 YUV420P → RGB24 |
| `schedule.hpp/.cpp` | `cls_schedule` | 按 `CFG_SCHEDULE_TABLE` 判断当前时段是否检测 |

## 一、`handler()` 每帧 12 步

顺序与原项目 `camera.cpp::handler()` 一致，只摘掉 `overlay()`（draw 已删）和 `check_config()`（配置写死）：

| # | 函数 | 做什么 |
| --- | --- | --- |
| 0 | `reconnect()` | 消费 `want_restart_`（看门狗/网页）：停录像、关设备、重开、用新首帧 `alg_->reset()` 重建背景 |
| 1 | `prepare()` | `++frame_index_` / `frame_no_`，给主线程看门狗的心跳 |
| 2 | `resetimages()` | 清本帧元数据，盖 `CLOCK_REALTIME` 时间戳 |
| 3 | `capture()` | `v4l2cam_->next(cur_)` 取帧（内部转成 YUV420P），拷进 `image_.yuv`；失败累计重连 |
| 4 | `ring_process()` | 本帧入 `slots_`（供事件开场回溯预录） |
| 5 | `detection()` | `alg_->diff(cur_)` → `image_.diffs`；暂停/跳帧时清零；处理 `skip_frames_` |
| 6 | `tuning()` | `noise_tune` / `threshold_tune` / `tune_smartmask` / `ref_frame_update` |
| 7 | `actions()` | 事件状态机、预录、写录像、存图、补录、切片、脚本钩子 |
| 8 | `snapshot()` | 消费 `want_snapshot_` 存一张 |
| 9 | `timelapse()` | 默认关闭（`CFG_TIMELAPSE_INTERVAL=0`，`#if` 编译期剔除） |
| 10 | `webu_frame()` | 有客户端且到帧率周期才 `picture_->encode()` + `g_hub.publish()` |
| 11 | `check_schedule()` | 时段表 + 手动暂停 → `pause_`，作用于**下一帧**的 `detection()` |
| 12 | `frametiming()` | `sleep_until(t_start_ + period * frame_index_)` 对齐 `CFG_FRAMERATE` |

三条铁律（顺序反了必出 bug）：
1. **先帧差、后背景更新**（`detection` 在 `tuning` 之前）。
2. **先入环、后开事件**（`ring_process` 在 `actions` 之前），否则预录少当前帧。
3. **预录按最旧→最近写**（`start_event` 里 `k = CFG_PRE_CAPTURE → 1`），否则录像开头倒放。

## 二、事件状态机

```text
空闲 ──diffs>threshold 连续 CFG_MINIMUM_MOTION_FRAMES 帧──▶ in_event_
                                                            │ 无运动 ≥ CFG_EVENT_GAP 秒
                                                            ▼
        ◀── postcap_ 递减到 0，movie_->stop() ── ending_（补录 CFG_POST_CAPTURE 帧）
```

| 函数 | 内容 |
| --- | --- |
| `actions_motion()` | 防抖：`diffs > threshold && diffs < threshold_maximum` 时 `++motion_streak_`，否则清零；达标且空闲 → `start_event()` |
| `start_event()` | `++event_no_` → `movie_->start(新文件)` → 从 `slots_` 正序补写 `CFG_PRE_CAPTURE` 帧 → 存开场图 → `CFG_ON_EVENT_START` / `CFG_ON_MOVIE_START` 钩子 |
| `actions_event()` | 事件/补录期间每帧 `movie_->write(cur_)`；超过 `CFG_MOVIE_MAX_TIME` → `slice_movie()`；静默超时切 `ending_`；`postcap_` 到 0 → `movie_->stop()` + 结束钩子 |
| `slice_movie()` | `stop()` 后立刻 `start()` 新文件、`movie_start_` 重置，无缝切片 |
| `actions()` | 先处理两个强制标志：`want_event_` → 直接 `start_event()`（不依赖本帧 `diffs`）、`want_event_end_` → 直接切 `ending_`（`SIGUSR1`），再走 `actions_motion()` 和事件期间定时存图 |

**为什么强制触发直接调 `start_event()`**：早期实现只是置 `motion_streak_ = CFG_MINIMUM_MOTION_FRAMES`，但同一帧 `actions_motion()` 若 `diffs` 不够会走 `else` 把 streak 清零，事件永远开不了。

## 三、掉线重连

两条路径，互不冲突：

- **自动**：`capture()` 里 `next()` 连续失败 `CFG_DEVICE_TMO * CFG_FRAMERATE` 帧 → 停录像、清事件、`close()`、退避 `CFG_RECONNECT_SLEEP_SEC` 秒、`open()+next()`、成功则 `alg_->reset()` 重建背景。
- **外部**：`reconnect()` 消费 `want_restart_`（主线程看门狗或 `/action/restart`），逻辑相同但无退避。

## 四、`video_v4l2.cpp` 要点

- `xioctl()` 对 `EINTR` 重试（被信号打断属假失败）。
- `open()`：`QUERYCAP` 检查 `VIDEO_CAPTURE | STREAMING` → 依次试 `YUYV / MJPG / YU12` → `S_PARM` 设帧率 → `REQBUFS` 申请 `CFG_V4L2_BUFFERS` 块 → `QUERYBUF + mmap + QBUF` 全部入队 → `STREAMON`。
- `next()`：`poll(CFG_V4L2_TIMEOUT_MS)` → **先归还上一帧 `QBUF`，再 `DQBUF`**，保证成对；`p_->held` 记录手上唯一的缓冲。取到后按 `p_->fmt` 调 `conv_yuyv_to_yuv420p` / `conv_mjpg_to_yuv420p` / `conv_yu12_copy` 写入 YUV420P 输出。
- `frame_size()` 恒为 `w*h*3/2`（YUV420P），与 `alg` 只取 Y 平面、FFmpeg 三平面编码一致。
- `bytesused == 0` 或坏 MJPEG 帧时填 `128` 灰屏，不把未初始化数据送进检测。

## 五、`video_convert.cpp` 要点

| 函数 | 用途 |
| --- | --- |
| `conv_yuyv_to_yuv420p` | 抽 Y、隔行平均 U/V |
| `conv_mjpg_to_yuv420p` | libjpeg 解成 RGB24 → 最近邻缩放到 w×h → RGB→YUV420P |
| `conv_yu12_copy` | 直接 memcpy（YU12 就是 YUV420P 布局），不足补 128 |
| `conv_yuv420p_to_rgb` | 供 `encoding/picture.cpp` 压 JPEG |

## 六、`schedule.cpp` 要点

`k_rules[7] = CFG_SCHEDULE_TABLE` 直接编译成常量表，不解析字符串。`detection_enabled()`：
`CFG_PAUSE="on"` → 常暂停；`"off"` → 常检测；`"schedule"` → `localtime_r` 取 `tm_wday` 查表，比较当前时分是否在 `[start,end]`。
`check(bool &pause)` 在状态翻转时打一条日志，并写回 `pause`。

## 七、对外接口

| 调用方 | 用到的接口 |
| --- | --- |
| `app/motion.cpp` | `init / handler_startup / handler_shutdown / frame_count / running` |
| `app`（信号）、`transport`（网页动作） | `snapshot_now / trigger_event / force_event_end / request_restart / toggle_pause`（全部只写 `std::atomic`） |

私有成员 `cur_` / `image_` / `slots_` / `alg_` / `movie_` / `picture_` **只由相机线程访问**，无锁。

## 八、相关配置

`CFG_WIDTH/HEIGHT/FRAMERATE`、`CFG_V4L2_*`、`CFG_DEVICE_TMO`、`CFG_RECONNECT_SLEEP_SEC`、
`CFG_THRESHOLD`、`CFG_MINIMUM_MOTION_FRAMES`、`CFG_EVENT_GAP`、`CFG_PRE/POST_CAPTURE`、`CFG_RING_SIZE`、
`CFG_MOVIE_MAX_TIME`、`CFG_PICTURE_OUTPUT`、`CFG_WEB_STREAM_FPS`、`CFG_WEB_QUALITY`、`CFG_STREAM_MOTION`、
`CFG_PAUSE` + `CFG_SCHEDULE_TABLE` —— 见 [../../../config/README.md](../../../config/README.md)。

## 九、读代码顺序

`camera.hpp`（成员清单）→ `camera.cpp::handler()` → `init()` → `capture()` → `start_event()` / `actions()` → `actions_event()` → `video_v4l2.cpp::next()` → `video_convert.cpp` → `schedule.cpp`。
然后去 [../detect/README.md](../detect/README.md) 看 `diff()` 到底怎么算 `diffs`。
