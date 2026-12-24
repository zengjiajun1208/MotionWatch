# tests —— 测试与回归

> 索引：[../docs/README_INDEX.md](../docs/README_INDEX.md) ｜ 快速开始：[../docs/start.md](../docs/start.md)

## 当前状态

对应 sserver 的 `tests/` 目录，本项目目前**只有目录，没有自动化测试框架和测试用例**。
原因：程序强依赖真实 V4L2 设备、FFmpeg 编码器、网络端口和文件系统，单机跑单进程，没有可注入的 mock 层。

因此这里的验收方式是**手工冒烟清单**：改动后按下面顺序过一遍，逐项确认。

## 构建检查（Windows 本机也能做）

| # | 检查 | 期望 |
| --- | --- | --- |
| 1 | 所有本地 `#include "..."` 都能在 `config/` 或 `Makefile` 的 `DIRS` 里找到 | 无缺失 |
| 2 | 头文件里声明的方法在对应 `.cpp` 都有实现 | 无「声明了没实现」 |
| 3 | 代码里没有 `cls_config` / `edit_set` / `params_load` / `netcam` / `alg_sec` / `draw` / `dbse` 等已删模块引用 | 注释除外 |
| 4 | `Makefile` 的 `DIRS` 覆盖了所有含 `.cpp` 的目录 | 新增目录必登记 |

完整编译需在 Linux 上做（本机 Windows 无 V4L2 / FFmpeg / MHD / spdlog 头）。

## 启动冒烟（Linux 开发板）

| # | 操作 | 期望 |
| --- | --- | --- |
| 1 | `make` | 无 error，生成 `motion_slim2` |
| 2 | `./motion_slim2` | 日志出现 `V4L2 opened`、`camera init done`、`HTTP browse`、`camera handler started` |
| 3 | `tail -f motion_slim2.log` | 持续输出，无 `ERR`/反复 `camera lost` |
| 4 | `ls /dev/video0` 权限 | 普通用户可读，或已加入 `video` 组 |
| 5 | `Ctrl+C` | 日志出现 `shutting down`、`camera handler stopped`、`Motion terminating`，退出码 0 |

## HTTP 冒烟

| # | 操作 | 期望 |
| --- | --- | --- |
| 6 | `http://<IP>:8080/` | 首页可见 |
| 7 | `/stream` | 画面连续，关闭页面后日志出现 `MJPEG client disconnected` |
| 8 | 两个浏览器同时开 `/stream` | 日志 `clients=2`，都有画面；关掉一个 `clients=1` |
| 9 | `/static` | 返回一张 JPEG |
| 10 | `/action/pause` 再点一次 | 日志 `manual pause on` / `off` |
| 11 | `/action/restart` | `restart requested` → 设备重开 |
| 12 | `/action/snapshot` | `./media/snapshot-*.jpg` 生成且能打开 |
| 13 | `/action/event` | `event N START` → 生成 `.mkv` → 结束 `movie end` |

## 检测与事件冒烟

| # | 操作 | 期望 |
| --- | --- | --- |
| 14 | 画面静止 30 秒 | 不产生事件、不产生文件（智能掩码/噪声校准不误报） |
| 15 | 在镜头前晃动 | 连续 3 帧后 `event N START`；期间每约 1 秒存一张 `.jpg` |
| 16 | 停止晃动，等 `CFG_EVENT_GAP` 秒 | 补录 `CFG_POST_CAPTURE` 帧后 `event N END` |
| 17 | 突然开/关灯 | 日志 `lightswitch`，本帧不触发事件，随后几帧跳过检测 |
| 18 | 长时间持续运动 > `CFG_MOVIE_MAX_TIME` | 日志 `movie sliced`，生成第 2 个 `.mkv` |
| 19 | `ffprobe ./media/movie-*.mkv` | 能读出 H.264、时长合理、首尾帧完整 |
| 20 | 拔掉 USB 摄像头再插回 | `camera lost, reconnecting` → `camera recovered, reference rebuilt` |

## 信号冒烟

```bash
pid=$(pidof motion_slim2)
kill -ALRM $pid    # 立即多一张 snapshot
kill -USR1  $pid    # 事件中：直接进补录并结束
kill -HUP   $pid    # deinit + init，事件计数归零，Web 仍可访问
kill -TERM  $pid    # 优雅退出，录像文件可播放
```

## 守护进程冒烟（`CFG_DAEMON=1` 重新编译后）

| # | 操作 | 期望 |
| --- | --- | --- |
| 21 | 启动后 shell 立即返回 | 进程脱离终端，`ps` 能看到 |
| 22 | `ls ./media/` | 文件仍写在**启动目录**下（守护进程不 `chdir("/")`） |

## 将来加自动化测试的建议

若引入测试框架，优先做**不需要硬件**的三层：
1. 纯函数单测：`video_convert.cpp` 的 4 个转换、`util_event_name()`、`util_clamp()`、`cls_alg` 的合成帧差（可脱离 V4L2 构造 `uint8_t` 缓冲）。
2. `cls_schedule::detection_enabled()`：注入固定 `time_t` 后验证时段表。
3. `FrameHub` 并发：生产者/消费者线程跑固定帧数，验证 `seq` 单调、无重复无撕裂。

这三层都不需要打开 `/dev/video0`，可以先覆盖算法与工具层；涉及 MHD / FFmpeg / V4L2 的部分继续用上面的手工清单。
