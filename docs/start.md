# 快速开始

> 配套：[README_INDEX.md](README_INDEX.md)（文档索引与阅读顺序）、[src_architecture_overview.md](src_architecture_overview.md)（整体框架）。
> 目标：在 Linux 开发板上把 `motion_slim2` 编译、跑起来、验证、调参。

## 一、环境（Linux / 开发板）

本项目只用本地 V4L2 摄像头，需要内核支持 `CONFIG_VIDEO_DEV`，设备节点默认 `/dev/video0`。

```bash
sudo apt install g++ pkg-config \
                 libjpeg-dev libmicrohttpd-dev libspdlog-dev \
                 libavcodec-dev libavformat-dev libavutil-dev ffmpeg
```

Windows 上没有 V4L2 / FFmpeg / MHD / spdlog 头，无法在本地编译。

## 二、编译

```bash
cd motion_slim2
make            # 生成 ./motion_slim2
make clean      # 清理
```

`Makefile` 要点：

- `DIRS` 列出所有分层目录，逐个生成 `-I`，`SOURCES` 按目录收集 `*.cpp`，一次 `g++` 链接。
- `-DSPDLOG_HEADER_ONLY`：让 spdlog 以头文件方式编译，避免 Debian 系动态库链接报未定义符号。
- FFmpeg 的 cflags/libs 由 `pkg-config` 提供。
- **新增模块目录**：在 `DIRS` 加一行即可，同时按 [README_INDEX.md](README_INDEX.md) 的维护约定补 README。

## 三、运行

```bash
./motion_slim2
# 或让它在后台脱离终端：把 config/config.h 的 CFG_DAEMON 改成 1 后重新 make
```

启动后看日志 `./motion_slim2.log`（也在控制台输出）：

```text
[INF] ==== motion_slim2 starting ====
[INF] V4L2 opened: /dev/video0 640x480 YUYV @ 15 fps, 4 mmap buffers
[INF] camera init done: 640x480 @ 15 fps, threshold=3000 noise=20 ring=30
[INF] HTTP browse: http://0.0.0.0:8080/ (or /stream)
[INF] camera handler started
```

优雅退出：`Ctrl+C` / `kill -TERM <pid>`，会停相机线程、flush 录像文件尾、flush 日志。

## 四、验证（1 分钟冒烟）

| 检查 | 操作 | 期望 |
| --- | --- | --- |
| 首页 | 浏览器打开 `http://<板子IP>:8080/` | 看到 `<img src="/stream">` 页面 |
| 实时流 | 打开 `http://<IP>:8080/stream` | 连续画面（MJPEG） |
| 单帧 | 打开 `http://<IP>:8080/static` | 一张 JPEG |
| 抓拍 | 打开 `/action/snapshot` | `./media/snapshot-*.jpg` |
| 暂停 | `/action/pause` 再点一次 | 日志 `manual pause on/off` |
| 触发事件 | `/action/event` | 日志 `event N START`，`./media/` 下出现 `.mkv` 与 `.jpg` |
| 重启设备 | `/action/restart` | 日志 `restart requested` → `camera recovered` |
| 录像 | 在镜头前晃动几秒 | 事件结束后 `movie end`，`ffprobe` 能读出 H.264 流 |

```bash
ls -lh ./media/
tail -f ./motion_slim2.log
```

## 五、调参（唯一入口 `config/config.h`）

改完必须 `make` 重新编译，没有热更新。

| 想要的效果 | 改哪个宏 |
| --- | --- |
| 换摄像头 / 分辨率 / 帧率 | `CFG_V4L2_DEVICE`、`CFG_WIDTH`、`CFG_HEIGHT`、`CFG_FRAMERATE`、`CFG_V4L2_FORMAT` |
| 太灵敏 / 太迟钝 | `CFG_THRESHOLD`（变化像素数门限）、`CFG_NOISE_LEVEL`（单像素容差）、`CFG_MINIMUM_MOTION_FRAMES`（防抖帧数） |
| 开关智能掩码 / 去噪 | `CFG_SMART_MASK_SPEED`（0=关）、`CFG_DESPECKLE_FILTER`、`CFG_MIN_BLOB_SIZE` |
| 开灯导致误报 | `CFG_LIGHTSWITCH_PERCENT`、`CFG_LIGHTSWITCH_FRAMES` |
| 事件时长 / 预录 / 补录 | `CFG_EVENT_GAP`、`CFG_PRE_CAPTURE`、`CFG_POST_CAPTURE`、`CFG_RING_SIZE` |
| 录像容器 / 码率 / 切片 | `CFG_MOVIE_OUTPUT`、`CFG_MOVIE_CONTAINER`、`CFG_MOVIE_BPS`、`CFG_MOVIE_MAX_TIME`、`CFG_MOVIE_GOP` |
| 网页端口 / 流帧率 / 画质 | `CFG_WEB_PORT`、`CFG_WEB_STREAM_FPS`、`CFG_WEB_QUALITY` |
| 网页动作开关 | `CFG_WEB_ACTION_*`（`CFG_WEB_ACTION_CONFIG` 恒 0，不允许网页改配置） |
| 定时检测时段 | `CFG_PAUSE`（`on`/`off`/`schedule`）+ `CFG_SCHEDULE_TABLE` |
| 输出目录 / 日志 | `CFG_TARGET_DIR`、`CFG_LOG_FILE`、`CFG_LOG_LEVEL` |
| 守护进程 / 看门狗 / 重连 | `CFG_DAEMON`、`CFG_WATCHDOG_TMO`、`CFG_DEVICE_TMO`、`CFG_RECONNECT_SLEEP_SEC` |
| 事件脚本钩子 | `CFG_ON_EVENT_START` / `CFG_ON_EVENT_END` / `CFG_ON_MOVIE_*`（空=不执行） |

详见 [config/README.md](../config/README.md)。

## 六、信号操作

```bash
pid=$(pidof motion_slim2)
kill -ALRM $pid     # 立即抓拍一张
kill -USR1 $pid     # 强制结束当前事件（停录像、进补录）
kill -HUP  $pid     # 重新初始化（deinit + init）
kill -TERM $pid     # 优雅退出
```

**一次只发一个信号、等日志确认后再发下一个**：信号处理器只写 `volatile sig_atomic_t g_motsignal`，
这是单一槽位，连续快速发多个信号会互相覆盖，只有最后一个生效。

信号表与实现见 [src/app/README.md](../src/app/README.md)。

## 七、排错

| 现象 | 原因 / 处理 |
| --- | --- |
| `open /dev/video0 failed: Permission denied` | `sudo usermod -aG video $USER` 后重新登录，或 `chmod 666 /dev/video0` |
| `VIDIOC_S_FMT: no supported pixel format` | `open()` 会自动依次试 `YUYV / MJPG / YU12`；仍失败说明摄像头不支持 640×480，改 `CFG_WIDTH/HEIGHT` |
| `cannot get first image` | 设备被占用（先关掉其它程序），或调大 `CFG_V4L2_TIMEOUT_MS` |
| `MHD_start_daemon failed on port 8080` | 端口占用，改 `CFG_WEB_PORT`；Web 起不来不影响检测（只打 WRN） |
| 浏览器画面不动 | 确认 `/stream` 而不是首页；看 `g_hub.clients` 日志；`reader` 会阻塞等新帧，若相机线程停了会结束流 |
| 录像 0 字节 / 打不开 | 事件结束时 `movie_->stop()` 才会 `av_write_trailer`；被 `kill -9` 强杀必然损坏，用 `TERM` 退出 |
| 一直误报 | 提高 `CFG_THRESHOLD` / `CFG_NOISE_LEVEL`，调 `CFG_SMART_MASK_SPEED`，避开光线突变 |
| 完全不触发 | `/action/event` 能触发说明输出链正常，问题在检测：临时降低 `CFG_THRESHOLD` 到 500 观察日志里的 `diffs` |
| 链接报 `spdlog` 未定义符号 | 确认 `Makefile` 有 `-DSPDLOG_HEADER_ONLY`（`spdlog.hpp` 里也有双保险） |
| `pkg-config` 找不到 avcodec | 装 `libavcodec-dev` 等 dev 包；交叉编译需设置 `PKG_CONFIG_PATH` |

## 八、改动后的最小回归

见 [tests/README.md](../tests/README.md) 的手工冒烟清单（当前没有自动化测试框架）。

## 九、下一步读什么

- 想看懂全局 → [src_architecture_overview.md](src_architecture_overview.md)
- 想按顺序读源码 → [README_INDEX.md](README_INDEX.md) 的「推荐阅读顺序」
- 原项目对照与删减清单 → [../README.md](../README.md)
