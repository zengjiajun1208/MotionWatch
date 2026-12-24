# motion_slim2

参考 `motion/`（Motion 4.6.0 改版）重新裁剪出的项目：保留原项目的启动链、Capture 每帧循环、V4L2 采集、帧差检测、图片/录像存储、HTTP 浏览；删掉点名的模块，配置全部写死在 `config.h` 的宏里。

原 `motion/` 目录一个文件都没动。

## 文档导航（阅读顺序）

参照低延迟视频流系统（sserver）的文档组织：`docs/` 放全局文档，**每个模块目录一份 `README.md`**。

| 文档 | 内容 |
| --- | --- |
| [docs/README_INDEX.md](docs/README_INDEX.md) | **文档索引 + 推荐阅读顺序** + 与 sserver 的分层对照 |
| [docs/src_architecture_overview.md](docs/src_architecture_overview.md) | 整体框架：分层、线程模型、一帧 12 步数据流、事件状态机、并发所有权 |
| [docs/start.md](docs/start.md) | 依赖、编译、运行、验证、调参、排错 |
| [src/README.md](src/README.md) | `src/` 分层依赖方向与新增模块流程 |
| [src/app/README.md](src/app/README.md) | 启动链、信号表、守护进程、主循环看门狗 |
| [config/README.md](config/README.md) | 全部参数分组速查（唯一参数来源） |
| [src/common/README.md](src/common/README.md) 及 `common/log|model|util/README.md` | 公共层：日志、全局结构、工具函数 |
| [src/modules/README.md](src/modules/README.md) 及 `capture|detect|encoding|transport/README.md` | 四个业务模块 |
| [tests/README.md](tests/README.md) | 当前测试状态与手工冒烟清单 |

第一次接手建议按这个顺序：`docs/start.md` → `docs/src_architecture_overview.md` → `src/app/README.md` → `config/README.md` → **`src/modules/capture/README.md`（核心）** → `detect` → `encoding` → `transport` → `common`。详见 [docs/README_INDEX.md](docs/README_INDEX.md)。

## 目录（分层结构）

参照 `app / common / config / modules / tests` 分层组织：

```text
motion_slim2/
├── Makefile                    直接 g++ 编译，DIRS 列出全部分层目录
├── README.md
├── config/
│   └── config.h                全部参数写成宏，唯一需要改的文件
├── src/
│   ├── app/
│   │   └── motion.cpp          入口：main、cls_motapp、信号、守护进程、看门狗
│   ├── common/
│   │   ├── log/                spdlog.hpp/.cpp  唯一日志实现
│   │   ├── model/              motion.hpp  全局结构 ctx_image_data / ctx_ring_slot
│   │   └── util/               util.hpp/.cpp  时间格式化、建目录、脚本钩子、文件名
│   └── modules/
│       ├── capture/            camera（每帧循环+事件状态机）、video_v4l2、video_convert、schedule
│       ├── detect/             alg：帧差、EedDl 去噪、连通域、noise_tune、智能掩码、ref_dyn 背景更新
│       ├── encoding/           movie（FFmpeg 录像）、picture（libjpeg 存图）
│       └── transport/          webu：HTTP 服务 + 路由 + multipart MJPEG + 按需压帧
└── tests/                      预留
```

**删掉的模块**：`netcam`（网络摄像头）、`alg_sec`（次级检测）、`video_loopback`（回环摄像头）、`draw`（水印/定位框）、`dbse`（数据库）、`sound`、`conf.hpp/.cpp`（整个配置解析系统）、`logger.cpp`（第二套日志）、`webu_post/json/text/file/allcam/mpegts`。没有 `motion.conf`、没有命令行解析、没有 `config_dir`、没有热更新、没有配置写回。

## 运行链路（保持原项目结构）

`motion.cpp::main` → `cls_motapp::init`（日志 → 建目录 → 相机 init → Web startup → 相机线程）→ 主循环看门狗。

`cls_camera::handler()` 每帧顺序，与原项目 `camera.cpp::handler()` 一致，只摘掉 `overlay()`（draw 已删）和 `check_config()`（配置写死）：

```text
prepare -> resetimages -> capture -> ring_process -> detection -> tuning
        -> actions -> snapshot -> timelapse -> webu_frame
        -> check_schedule -> frametiming
```

`actions()` 里保持：连续帧防抖触发事件、环形缓冲回溯预录、事件期间逐帧写录像、定时存图、`event_gap` 判结束、`post_capture` 补录、录像超时切片。

`webu_frame()` 对应原项目 `loopback()`：只保留 `webu_getimg_main` 这一 MJPEG 帧生产动作，删掉了 `vlp_putpipe`。

## 配置（全部宏）

`config.h` 按 `参数.txt` 写死，分组：系统、相机、检测、定时任务、图片、录像、HTTP 浏览、网页动作、脚本钩子。几个关键点：

- 没有 `cls_config` 对象、没有 `edit_set()`、没有 `params_load()`、没有 `process()`；各模块直接读宏
- `CFG_SCHEDULE_TABLE` 是一张常量表，`schedule.cpp` 直接读它填时段，不再解析 `schedule_params` 字符串
- `CFG_WEB_ACTION_*` 是网页动作开关，替代 `webcontrol_actions` 子参数组；`CFG_WEB_ACTION_CONFIG` 恒为 0（配置写死，不允许网页改）
- `v4l2_params` 对应的驱动控件写死为空（`CFG_V4L2_CTRL_COUNT 0`）
- 需要打开的功能已经打开：`noise_tune`、`smart_mask_speed 5`、`lightswitch_percent 40`、`picture_output on`、`movie_output on`、`schedule`
- 运行态变量（`noise`、`threshold`、`pause`、`frame_skip`、事件计数）仍是对象成员，只是初值来自宏——它们会被 `noise_tune()` / `check_schedule()` 在运行期修改，不能写成常量
- 改参数、开关功能：编辑 `config/config.h` 后 `make`

## 依赖与编译（Linux 开发板）

```bash
sudo apt install g++ pkg-config libjpeg-dev libmicrohttpd-dev libspdlog-dev \
                 libavcodec-dev libavformat-dev libavutil-dev ffmpeg
cd motion_slim2
make
./motion_slim2
```

- 浏览器 `http://<板子IP>:8080/` 看实时画面；`/stream` 纯 MJPEG，`/static` 单帧
- 网页动作：`/action/snapshot`、`/action/pause`、`/action/restart`、`/action/event`
- 图片/录像在 `./media/`，日志 `./motion_slim2.log`（spdlog 滚动文件）
- `Ctrl+C` 优雅退出：停相机线程、flush 录像文件尾、flush 日志

## 信号与守护进程（参考原项目 motion.cpp）

`motion.cpp` 用 `sigaction` 注册多信号，行为与原项目一致：

| 信号 | 行为 | 对应调用 |
| --- | --- | --- |
| `SIGINT` / `SIGQUIT` / `SIGTERM` | 优雅退出（停相机线程、flush 录像文件尾、flush 日志） | `g_stop=1` |
| `SIGALRM` | 立即抓拍一张快照 | `cam_.snapshot_now()` |
| `SIGUSR1` | 强制结束当前运动事件（停止录像、进入补录） | `cam_.force_event_end()` |
| `SIGHUP` | 重新加载（配置写死，等价于重启：`deinit` + 再 `init`） | `g_stop=1; restart_=true` |
| `SIGCHLD` / `SIGPIPE` | 自动回收子进程 / 忽略（防止客户端断开导致 `SIGPIPE` 杀进程） | `waitpid` 循环 / `SA_NOCLDWAIT` |

主循环每 200ms 检查信号并分发；另有看门狗：相机线程心跳（帧计数）停滞超过 `CFG_WATCHDOG_TMO` 秒即触发 `request_restart()` 重连。

守护进程由 `config.h` 的 `CFG_DAEMON` 控制（默认 0）。置 1 时 `init` 早期 `fork()` + `setsid()` + 把 stdin/stdout/stderr 重定向到 `/dev/null` + 忽略 `SIGTTOU/TTIN/TSTP`，再继续初始化——注意**不 `chdir("/")`**（target_dir 是相对路径，需保留工作目录）。相机线程（`cls_camera::handler_startup` 起 `std::thread`）在 `daemonize` 之后才启动，避免 fork 时残留其它线程。

## 日志

只有 `spdlog` 一套：`spdlog.cpp` 实现 `Logger::init/getLogger/shutdown`（控制台 + 滚动文件），`spdlog.hpp` 提供 `LOGE/LOGW/LOGI/LOGD`。修掉了原项目 `spdlog.cpp` 引用不存在的 `Logger.h` 且未加入构建的问题；原 `logger.cpp` / `MOTION_LOG` 那套已删除。

## 参考对照

| 本文件 | 原项目 |
| --- | --- |
| `motion.cpp` | `motion.cpp` 的 `main` / `cls_motapp::init` / 看门狗 |
| `camera.cpp` | `camera.cpp` 的 `handler` / `init` / `ring_process` / `actions` |
| `alg.cpp` | `alg.cpp` 的 `diff` / `despeckle` / `noise_tune` / `ref_frame_update` |
| `video_v4l2.cpp` | `video_v4l2.cpp` 的 `xioctl` / mmap / `next` |
| `video_convert.cpp` | `video_convert.cpp` / `jpegutils.cpp` |
| `picture.cpp` | `picture.cpp` / `jpegutils.cpp` |
| `movie.cpp` | `movie.cpp` 的编码器初始化、PTS、flush |
| `schedule.cpp` | `schedule.cpp` / `camera.cpp::init_schedule` |
| `webu.cpp` | `webu.cpp` / `webu_ans.cpp` / `webu_stream.cpp` / `webu_getimg.cpp` |
| `util.cpp` | `util.cpp` |
| `spdlog.cpp` | 原 `src/spdlog.cpp` |

> 本机是 Windows，没有 V4L2 / FFmpeg / libmicrohttpd / spdlog 头，完整编译需在 Linux 上执行 `make`。
