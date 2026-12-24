# 源码架构总览

> 配套：[README_INDEX.md](README_INDEX.md)（阅读顺序）、[start.md](start.md)（跑起来）。
> 本文回答「整体框架是什么样」，不重复各模块 README 里的细节。

## 一、一句话定位

`motion_slim2` 是从 Motion 4.6.0（`motion/`）裁剪出的**单路、单摄像头、事件驱动的 V4L2 运动检测监控程序**：
采集 YUV420P → 帧差检测 → 连续 N 帧有运动才开事件 → 预录/录像/存图 → HTTP MJPEG 预览。
配置全部编译期写死，没有配置文件、没有热更新、没有网页写回。

## 二、分层图与依赖方向

```text
                       ┌──────────────────────────────┐
                       │  src/app/motion.cpp          │  入口：信号 / 守护进程 /
                       │  main · cls_motapp           │  启动链 / 主循环 / 看门狗
                       └────────────┬─────────────────┘
                                    │ 组合 cls_camera / cls_webu
       ┌──────────────────────────┼──────────────────────────┐
       ▼                          ▼                          ▼
┌───────────────┐        ┌────────────────┐        ┌──────────────────┐
│ modules/      │        │ modules/       │        │ modules/         │
│ capture       │───────▶│ detect         │        │ transport        │
│ camera（中枢）│        │ alg 帧差       │        │ webu HTTP/MJPEG  │
│ v4l2 / convert│        └────────────────┘        └────────▲─────────┘
│ schedule      │                                          │ g_hub 最新帧
└───────┬───────┘                                          │
        │ 调用                                             │
        ▼                                                  │
┌───────────────┐                                ┌─────────┴────────┐
│ modules/      │                                │ common/model      │
│ encoding      │  picture / movie               │ FrameHub（webu.hpp）│
│ picture/movie │                                │ ctx_image_data 等  │
└───────┬───────┘                                └──────────────────┘
        │
        ▼
┌───────────────────────────────────────────────────────────────────┐
│ common/log（spdlog）  ·  common/util（时间/目录/脚本/文件名）        │
│ config/config.h（全宏参数）                                        │
└───────────────────────────────────────────────────────────────────┘
```

**依赖是单向的**：`app → modules → common/config`。
`common/*` 与 `config/` 不 include 任何 `modules/` 头文件；模块之间只有 `capture` 主动调用 `detect` / `encoding` / `transport`，反向没有调用（transport 通过全局 `g_hub` 与相机线程交换帧，不持有 `cls_camera` 以外的反向依赖；网页动作通过 `cls_camera` 的原子量接口单向写入）。

## 三、线程模型（重点）

| 线程 | 由谁创建 | 做什么 | 周期 |
| --- | --- | --- | --- |
| 主线程 | 系统 | `setup_signals` → `init` → `loop` 分发信号 + 看门狗 → `deinit` | 200 ms 轮询 |
| **相机线程** | `cls_camera::handler_startup()` 起 `std::thread` | `handler()` 每帧全流程：采集、检测、事件、存盘、推帧、帧率对齐 | `CFG_FRAMERATE` = 15 fps |
| MHD 线程 | `MHD_start_daemon`（内部轮询线程池） | 处理 HTTP 请求；`/stream` 的 reader 阻塞等待新帧并发 multipart | 每连接一条 |
| 脚本子进程 | `util_exec_command`（`system("... &")`） | 事件开始/结束等钩子 | 按需 |

**跨线程交接只有三种通道**：

| 通道 | 写方 | 读方 | 保护 |
| --- | --- | --- | --- |
| `std::atomic` 标志（`want_snapshot_` / `want_event_` / `want_event_end_` / `want_restart_` / `manual_pause_` / `handler_stop_`） | 主线程、MHD 线程 | 相机线程 | 原子量，`exchange(false)` 消费一次 |
| `frame_no_` / `handler_running_` | 相机线程 | 主线程（看门狗） | 原子量 |
| `FrameHub g_hub`（`jpeg` / `seq` / `clients` / `stop`） | 相机线程 `publish()` | MHD 线程 `reader()` | `std::mutex` + `std::condition_variable` |

相机线程独占 `cur_`（当前帧）、`image_`、`slots_`（环形缓冲）、`alg_` / `movie_` / `picture_`，**没有第二个人写**，因此这些对象内部不需要锁。

## 四、一帧的完整数据流（重点）

`cls_camera::handler()` 的顺序与原项目 `camera.cpp::handler()` 一致，只摘掉了 `overlay()`（draw 已删）和 `check_config()`（配置写死）：

```text
while (!handler_stop_):
  reconnect()        ← 看门狗/网页触发的重启标志（want_restart_）
  prepare()          ← ++frame_index_ / frame_no_（给主线程看门狗的心跳）
  resetimages()      ← 清本帧元数据、盖 CLOCK_REALTIME 时间戳
  capture()          ← v4l2cam->next(cur_) 取帧并转成 YUV420P；失败累计重连
  ring_process()     ← 本帧入环形缓冲 slots_（供事件开场回溯预录）
  detection()        ← alg->diff(cur_) 得到 image_.diffs；暂停/跳帧时清零
  tuning()           ← noise_tune / threshold_tune / tune_smartmask / ref_frame_update
  actions()          ← 事件状态机、预录、写录像、存图、补录、切片、脚本钩子
  snapshot()         ← want_snapshot_ 时存一张
  timelapse()        ← 默认关闭（CFG_TIMELAPSE_INTERVAL=0，编译期剔除）
  webu_frame()       ← 有客户端且到帧率周期，才 encode JPEG 并 g_hub.publish()
  check_schedule()   ← 时段表 + 手动暂停 → pause_，作用于下一帧 detection
  frametiming()      ← sleep_until(t_start_ + period * frame_index_) 对齐 15fps
```

**数据形态**：全项目统一 **YUV420P**，一帧 `w*h*3/2` 字节（640×480 → 460800 B）。
V4L2 侧可能是 YUYV / MJPG / YU12，由 `video_convert.cpp` 转换；检测只吃 Y 平面（`w*h`），FFmpeg 直接按三平面编码，JPEG 分支再转 RGB24。

**三个「先…后…」铁律**（弄反就会出诡异 bug）：
1. 先 `diff()` 帧差，后 `ref_frame_update()` 背景更新 —— 顺序反了等于当前帧减自己，`diffs` 恒为 0。
2. 先 `ring_process()` 入队，后 `actions()` 开事件 —— 否则预录会少当前帧。
3. 先 `start_event()` 按最旧→最近补写预录帧，再写当前帧 —— 否则录像开头倒放。

## 五、事件状态机（重点）

```text
        diffs > threshold 连续 CFG_MINIMUM_MOTION_FRAMES 帧
  空闲 ───────────────────────────────────────────────▶ 事件进行中 in_event_
   ▲                                                        │
   │                                         无运动且超过 CFG_EVENT_GAP
   │                                                        ▼
   │                                              补录中 ending_（postcap_ 帧）
   │                                                        │ postcap_ 递减到 0
   └────────────────────────────────────────────────────────┘
                    movie_->stop() + on_event_end 钩子
```

细节：
- **开场** `start_event()`：`event_no_++` → `movie_->start(新文件名)` → 从 `slots_` 按时间正序补写 `CFG_PRE_CAPTURE` 帧 → 存开场图 → 执行 `CFG_ON_EVENT_START` / `CFG_ON_MOVIE_START`。
- **进行中** `actions_event()`：每帧 `movie_->write(cur_)`；超过 `CFG_MOVIE_MAX_TIME` 秒则 `slice_movie()` 无缝切新文件；事件期间按 `CFG_FRAMERATE` 间隔存图。
- **结束** `actions_event()`：静默 `CFG_EVENT_GAP` 秒 → `ending_`，再补录 `CFG_POST_CAPTURE` 帧 → `movie_->stop()`（内部 flush 编码器 + 写文件尾）→ 执行 `CFG_ON_EVENT_END` / `CFG_ON_MOVIE_END`。
- **强制路径**：网页 `/action/event` 或 `trigger_event()` 直接 `start_event()`（不依赖本帧 `diffs`）；`SIGUSR1` → `force_event_end()` 直接切到 `ending_`。
- **掉线**：`capture()` 连续失败 `CFG_DEVICE_TMO * CFG_FRAMERATE` 帧 → 停录像、关设备、退避 `CFG_RECONNECT_SLEEP_SEC` 秒重开、用新首帧 `alg_->reset()` 重建背景。
- **暂停**：`pause_ = schedule_->check(...) || manual_pause_`，暂停帧 `diffs=0`，不触发事件。

文件名由 `util_event_name()` 统一生成：`{prefix}-{时间戳}-e{事件号:03d}-{序号:04d}.{ext}`，落在 `CFG_TARGET_DIR`（默认 `./media/`）。

## 六、外部依赖与库边界

| 依赖 | 用在哪 | 边界 |
| --- | --- | --- |
| Linux V4L2 + `poll`/`mmap` | `modules/capture/video_v4l2.cpp` | 只在本文件出现 `linux/videodev2.h` |
| libjpeg | `video_convert.cpp`（MJPG 解码）、`encoding/picture.cpp`（JPEG 编码） | `jpeglib.h` |
| FFmpeg（avcodec / avformat / avutil） | `modules/encoding/movie.cpp` | 唯一使用 FFmpeg 的文件 |
| libmicrohttpd | `modules/transport/webu.cpp` | 唯一使用 MHD 的文件 |
| spdlog（header-only） | `common/log/spdlog.*` | 全项目唯一日志，`SPDLOG_HEADER_ONLY` |
| pthread / C++17 标准库 | 全局 | `std::thread`、`atomic`、`mutex`、`condition_variable` |

构建：根目录 `Makefile`，`DIRS` 列出所有分层目录并逐个 `-I`，`SOURCES` 按目录收集 `*.cpp`，一次 `g++` 链接。

## 七、与低延迟视频流系统（sserver）的对照

| 维度 | sserver | motion_slim2 |
| --- | --- | --- |
| 目标 | 持续低延迟推流 | 事件驱动的检测 + 录像 + 预览 |
| 采集 → 编码 → 传输 | 全帧常态流动，追求端到端延迟 | 全帧常态只在相机线程内流动；**无人看不压 JPEG**，**无事件不写文件** |
| `transport` 层协议 | RTP / H.264（截图里的 `common/net`、`H264AnnexB.h`、`RtpProtocol.h`） | HTTP `multipart/x-mixed-replace` MJPEG；无 RTP、无 TS |
| `encoding` 层 | 实时编码推流 | libjpeg 存图 + FFmpeg 写 MKV 文件（事件期间才启动） |
| 并发层 | 独立的 `common/concurrency`、`metrics` | 只有 2+1 类线程，锁集中在 `FrameHub`，看门狗用原子帧计数 |
| 配置层 | `AppConfig.cpp/.h` 运行时解析 | `config/config.h` 编译期宏 |

**阅读本项目时可以借用 sserver 的心智模型**：`capture` 是生产者、`transport` 是消费者、中间用「最新帧 + 锁 + 序号」交接（`FrameHub`）；区别是本项目这个队列里装的是 JPEG，且生产是按需的。

## 八、按文件读源码的顺序

1. `src/app/motion.cpp`（213 行，入口）
2. `config/config.h`（114 行，所有开关）
3. `src/modules/capture/camera.hpp` + `camera.cpp`（成员 → 每帧循环 → 事件状态机）
4. `src/modules/capture/video_v4l2.cpp` + `video_convert.cpp`（帧从哪来）
5. `src/modules/detect/alg.cpp`（`diff` → `despeckle` → 调优 → 背景更新）
6. `src/modules/encoding/picture.cpp` + `movie.cpp`（帧到哪去）
7. `src/modules/transport/webu.cpp`（帧怎么给浏览器）
8. `src/common/*`（工具、日志、结构）
9. `Makefile`（新增模块时改 `DIRS`）

## 九、已知边界 / 不要误以为有

- 单路摄像头、单机、无鉴权（`CFG_WEB_AUTH` 目前未被 `webu.cpp` 使用）。
- 无 `netcam` / `alg_sec` / `video_loopback` / `draw` / `dbse` / `sound`，无配置热更新、无网页改配置。
- `timelapse()` 默认编译期剔除；`CFG_MOVIE_ALL_FRAMES`、`CFG_AREA_DETECT` 等宏当前无对应实现代码，属保留参数。
- 本机 Windows 没有 V4L2 / FFmpeg / MHD / spdlog 头，完整编译与运行需在 Linux 上做，见 [start.md](start.md)。
