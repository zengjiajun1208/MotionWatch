# 文档索引与阅读顺序

本套文档参照**低延迟视频流系统（sserver）**的组织方式：`docs/` 放全局性文档（索引、架构总览、快速开始），每个模块目录放一份自己的 `README.md`，做到「进哪个目录，先读哪个 README」。

> 本地没有 sserver 仓库源码，对齐的是它的目录与文档命名：`README_INDEX.md` / `src_architecture_overview.md` / `start.md`，以及每个模块一份 README 的约定。本项目内容全部依据 `motion_slim2` 实际代码编写。

## 一、文档地图

| 文档 | 回答什么问题 | 读者 |
| --- | --- | --- |
| [start.md](start.md) | 怎么装依赖、编译、运行、验证、调参、排错 | 第一次接手，想先跑起来 |
| [src_architecture_overview.md](src_architecture_overview.md) | 整体框架：分层、线程模型、一帧数据流、事件状态机、并发所有权 | 想看懂全局、准备改代码 |
| [../README.md](../README.md) | 项目定位、删减清单、与原 `motion/` 的对照 | 想知道「这是什么」 |
| [../src/README.md](../src/README.md) | 分层依赖方向、构建方式、新增模块流程 | 想加模块 / 改结构 |
| [../src/app/README.md](../src/app/README.md) | 启动链、信号、守护进程、主循环看门狗 | 读入口代码 |
| [../config/README.md](../config/README.md) | 全部参数分组、改参数流程 | 想调功能开关 |
| [../src/common/README.md](../src/common/README.md) | 公共层总览 | — |
| [../src/common/log/README.md](../src/common/log/README.md) | 唯一日志实现 | — |
| [../src/common/model/README.md](../src/common/model/README.md) | 全局数据结构 | — |
| [../src/common/util/README.md](../src/common/util/README.md) | 工具函数 | — |
| [../src/modules/README.md](../src/modules/README.md) | 业务模块划分与调用方向 | — |
| [../src/modules/capture/README.md](../src/modules/capture/README.md) | **核心**：每帧循环、事件状态机、V4L2、时段 | 必读 |
| [../src/modules/detect/README.md](../src/modules/detect/README.md) | 帧差检测、去噪、智能掩码、背景更新 | 必读 |
| [../src/modules/encoding/README.md](../src/modules/encoding/README.md) | JPEG 存图、MKV/H.264 录像 | — |
| [../src/modules/transport/README.md](../src/modules/transport/README.md) | HTTP 路由、MJPEG 流、帧交接 | — |
| [../tests/README.md](../tests/README.md) | 当前测试状态与手工冒烟清单 | 验收 / 回归 |

## 二、推荐阅读顺序（第一次接触本项目）

按这个顺序读，不需要来回翻：

1. **[start.md](start.md)** —— 先把程序跑起来，确认 `/dev/video0`、8080 端口、`./media/`。
2. **[src_architecture_overview.md](src_architecture_overview.md)** —— 建立全局图，重点看三件事：**线程模型**、**一帧的 12 步数据流**、**事件状态机**。这三张图记住了，后面都是细节。
3. **[src/app/README.md](../src/app/README.md)** + `src/app/motion.cpp` —— 入口只有 213 行：`setup_signals` → `main` 的 `do/while` → `cls_motapp::init` → `loop` → `deinit`。搞清楚「谁起的线程、信号怎么分发、看门狗怎么喂」。
4. **[config/README.md](../config/README.md)** + `config/config.h` —— 10 组宏过一遍。配置写死，所有行为的开关都在这里；看到代码里 `CFG_*` 就回来查。
5. **[src/modules/capture/README.md](../src/modules/capture/README.md)** + `camera.cpp` —— **全项目 60% 的阅读量**。`handler()` 的每帧顺序、`actions()` 的事件状态机、`start_event()` 的预录回溯、重连与切片都在这里。
6. **[src/modules/detect/README.md](../src/modules/detect/README.md)** + `alg.cpp` —— 三个量（`noise` / `diffs` / `threshold`）的分工，以及「先帧差、后背景更新」的铁律。
7. **[src/modules/encoding/README.md](../src/modules/encoding/README.md)** 与 **[src/modules/transport/README.md](../src/modules/transport/README.md)** —— 输出端：存图/录像、HTTP/MJPEG。
8. **[src/common/](../src/common/README.md)** 三个子目录 —— 日志、全局结构、工具函数，最后扫一眼即可。
9. **[tests/README.md](../tests/README.md)** —— 改动后按冒烟清单回归。

### 只想改某个功能时

| 目标 | 直接去 |
| --- | --- |
| 改灵敏度 / 误报 | `config/README.md` → `modules/detect/README.md` |
| 改事件时长、预录、补录、切片 | `config/README.md` → `modules/capture/README.md` |
| 改录像容器、码率、关键帧 | `modules/encoding/README.md` |
| 改网页、端口、MJPEG 帧率 | `modules/transport/README.md` |
| 加信号、守护进程、看门狗 | `src/app/README.md` |
| 加新模块 / 新目录 | `src/README.md`（Makefile 的 `DIRS`） |

## 三、与低延迟视频流系统（sserver）的分层对照

| sserver（截图） | motion_slim2 | 说明 |
| --- | --- | --- |
| `src/app/AppBootstrap.*`、`main.cpp` | `src/app/motion.cpp` | 单文件承担启动链、信号、主循环 |
| `src/config/AppConfig.*` | `config/config.h` | 无解析对象、无热更新，编译期宏 |
| `src/common/concurrency` / `metrics` / `net` / `time` | `src/common/log` / `model` / `util` | 本程序只有「主线程 + 相机线程 + MHD 线程」，并发原语集中在 `FrameHub` 与原子量，没有独立成层的必要 |
| `src/modules/capture` | `src/modules/capture` | 语义一致：采集 + 帧循环；本项目把事件状态机也放在这里 |
| `src/modules/encoding` | `src/modules/detect` + `src/modules/encoding` | 检测（帧差）独立成 `detect` 层 |
| `src/modules/transport` | `src/modules/transport` | **差异最大**：sserver 做 RTP/H.264 低延迟推流；本项目是 HTTP MJPEG 预览 + 事件触发的 MKV 文件录像 |
| `docs/README_INDEX.md`、`src_architecture_overview.md`、`start.md` | 同名三件套 | 组织方式完全对齐 |
| 每个模块一个 `README.md` | 同 | 见文档地图 |
| `tests/` | `tests/` | 本项目预留，当前为手工冒烟清单 |

一句话概括差异：sserver 是**持续推流**的低延迟管线，本项目是**事件驱动**的监控程序——图像平时只在相机线程内部流动，只有「检测到运动」才落盘录像、才给浏览器压 JPEG。

## 四、文档维护约定

- **不写行号**，只写函数名、类名、宏名：代码一改行号就失效。
- 改某个类的公开方法，同步更新对应 README 的「对外接口」表。
- 改 `config/config.h`，同步更新 `config/README.md` 的参数表。
- 新增模块目录：`Makefile` 的 `DIRS` 加一行 → 新建该目录 `README.md` → 在 `src/README.md` 和本索引登记 → 更新 `src_architecture_overview.md` 的分层图。
- 每个 README 只写本目录的事；跨模块的调用链写在 `src_architecture_overview.md`。
