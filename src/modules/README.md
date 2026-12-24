# modules —— 业务模块层

> 上层：[../README.md](../README.md) ｜ 整体框架：[../../docs/src_architecture_overview.md](../../docs/src_architecture_overview.md)

## 职责

对应 sserver 的 `src/modules/`。四个子模块按数据在流水线中的位置划分：

```text
   V4L2 设备
       │
       ▼
┌─────────────┐   YUV420P 帧    ┌─────────────┐
│  capture    │ ──────────────▶ │   detect    │  cls_alg::diff → diffs
│  camera 中枢│ ◀────────────── │             │
└──────┬──────┘                 └─────────────┘
       │ 事件期间 / 抓拍
       ├──────────────────────▶ ┌─────────────┐
       │                        │  encoding   │  picture(JPEG) / movie(MKV)
       │                        └─────────────┘
       │ 每帧按需压 JPEG
       └──────────────────────▶ ┌─────────────┐
             g_hub.publish()    │  transport  │  webu HTTP / MJPEG
                                └─────────────┘
```

**`capture` 是中枢**：`cls_camera::handler()` 主动调用其它三个模块；其它模块不回调 `handler()`。
`transport` 需要触发网页动作时，只调用 `cls_camera` 的原子量接口（`snapshot_now` / `toggle_pause` / `request_restart` / `trigger_event`），不直接改相机内部状态。

## 子模块 README

| 目录 | README | 文件 | 一句话职责 |
| --- | --- | --- | --- |
| `capture/` | [capture/README.md](capture/README.md) | `camera.*`、`video_v4l2.*`、`video_convert.*`、`schedule.*` | 采帧、每帧循环、事件状态机、帧率与时段 |
| `detect/` | [detect/README.md](detect/README.md) | `alg.*` | 帧差 → 去噪 → `diffs`，以及调优与背景更新 |
| `encoding/` | [encoding/README.md](encoding/README.md) | `picture.*`、`movie.*` | YUV420P → JPEG 文件 / MKV+H.264 文件 |
| `transport/` | [transport/README.md](transport/README.md) | `webu.*` | HTTP 路由 + MJPEG 流 + 最新帧交接 |

## 各模块的对外接口（谁调用谁）

| 提供方 | 接口 | 调用方 |
| --- | --- | --- |
| `capture::cls_camera` | `init / handler_startup / handler_shutdown / frame_count / running` | `app` |
| `capture::cls_camera` | `snapshot_now / trigger_event / force_event_end / request_restart / toggle_pause` | `app`（信号）、`transport`（网页） |
| `capture::cls_v4l2cam` | `open / next / close / width / height / frame_size` | `camera` |
| `capture::conv_*` | 4 个像素格式转换函数 | `video_v4l2`（YUYV/MJPG→YUV420P）、`encoding/picture`（YUV420P→RGB） |
| `capture::cls_schedule` | `check(bool&)` / `detection_enabled` / `paused` | `camera::check_schedule` |
| `detect::cls_alg` | `reset / diff / noise_tune / threshold_tune / tune_smartmask / ref_frame_update` + 访问器 | `camera` |
| `encoding::cls_picture` | `encode / save / save_jpeg` | `camera`（存图、`webu_frame`） |
| `encoding::cls_movie` | `start / write / stop / running` | `camera`（事件开场/进行中/结束/切片） |
| `transport::cls_webu` | `startup / shutdown / camera` | `app` |
| `transport::FrameHub g_hub` | `publish / clients_now / wake_all` | `camera::webu_frame`（写）、`webu::reader`（读） |

## 依赖约束

- 每个模块只 include 自己需要的 `common/` / `config.h` 和同层被它调用的模块头。
- `detect` / `encoding` / `transport` **不 include `camera.hpp`**（除了 `transport/webu.cpp` 为了网页动作需要 `cls_camera` 的公开接口，这是单向的：transport → capture 的公开原子量方法，不碰私有状态）。
- 全局 `g_hub` 定义在 `transport/webu.cpp`，由 `camera` 写入；这是唯一允许跨模块共享的可变全局。

## 新增模块

见 [../README.md](../README.md) 的「新增模块的流程」：建目录 → `Makefile` 的 `DIRS` 加一行 → 写 README → 在文档索引和架构图登记。

## 阅读顺序

1. [capture/README.md](capture/README.md)（先读 `camera.cpp::handler()` 的 12 步）
2. [detect/README.md](detect/README.md)
3. [encoding/README.md](encoding/README.md)
4. [transport/README.md](transport/README.md)
