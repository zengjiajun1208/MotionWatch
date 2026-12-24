# common/model —— 全局数据结构

> 上层：[../README.md](../README.md) ｜ 索引：[../../../docs/README_INDEX.md](../../../docs/README_INDEX.md)

## 职责

定义跨模块共用的**纯数据结构**和前向声明，不含任何行为逻辑。对应 sserver `common/model/` 里的 `EncodedFrame.h` 这类「跨层传递的数据单元」。

只有一个文件：`motion.hpp`。

## 全局结构

### `ctx_image_data` —— 一帧在流水线里的标记

| 字段 | 类型 | 含义 / 谁写 |
| --- | --- | --- |
| `yuv` | `vector<uint8_t>` | 当前帧 YUV420P 副本，`camera.cpp::capture()` 填 |
| `imgts` | `timespec` | `CLOCK_REALTIME` 时间戳，`resetimages()` 盖 |
| `diffs` | `int` | 本帧去噪后的变化像素数，`detection()` 填，`actions()` 用它与 `threshold` 比较 |
| `diffs_raw` | `int` | 原始变化数（诊断用） |
| `motion` | `bool` | 本帧判定有运动，`actions_motion()` 填 |
| `trigger` / `precap` / `postcap` / `save_pic` / `save_movie` | `bool` | 沿用原项目 `ctx_image_data` 的帧标记，精简实现里主要由事件状态机变量接管，字段保留便于扩展 |

### `ctx_ring_slot` —— 环形缓冲的一个槽

| 字段 | 含义 |
| --- | --- |
| `yuv` | 一整帧 YUV420P（`w*h*3/2` 字节） |
| `ts` | 该帧时间戳 |
| `motion` / `diffs` | 入队时的检测结果，供诊断 |

`cls_camera` 持有 `std::vector<ctx_ring_slot> slots_`（`CFG_RING_SIZE` 个槽），`ring_process()` 每帧入队，`start_event()` 从这里按**时间正序**回溯 `CFG_PRE_CAPTURE` 帧补写录像。

## 其它全局符号

| 符号 | 含义 |
| --- | --- |
| 前向声明 `cls_motapp / cls_camera / cls_webu / cls_alg / cls_v4l2cam / cls_picture / cls_movie / cls_schedule` | 让公共头不必 include 业务头，保持单向依赖 |
| `extern cls_motapp *g_app` | 全局应用指针，定义在 `src/app/motion.cpp`，目前只赋值未读取 |
| `CAPTURE_SUCCESS` / `CAPTURE_FAILURE` | 保留常量；当前 `video_v4l2::next()` 用 `bool` 返回 |

## 依赖

```
motion.hpp ──▶ config/config.h
          ──▶ common/log/spdlog.hpp
          ──▶ <cstdint> <ctime> <string> <vector>
```

`<ctime>` 提供 `struct timespec`，是全项目时间戳的基础。`config.h` 和 `spdlog.hpp` 被间接带进所有模块，所以每个 `.cpp` 都能用 `CFG_*` 宏和 `LOGx`。

## 设计约定

- 这里**只放数据，不放函数**（除了极小的内联访问器也没有）。所有行为都在 `modules/`。
- 不 include 任何 `modules/` 头文件；若新结构需要引用业务类型，用前向声明。
- 帧缓冲一律 `w*h*3/2` 的 YUV420P，不在结构里存 RGB/JPEG——JPEG 只在 `transport` 的 `FrameHub` 里以 `vector<uint8_t>` 存在。

## 相关配置

`CFG_RING_SIZE`、`CFG_PRE_CAPTURE`、`CFG_POST_CAPTURE` —— 见 [../../../config/README.md](../../../config/README.md)。结构读法见 [../../../docs/src_architecture_overview.md](../../../docs/src_architecture_overview.md) 的「一帧的完整数据流」。
