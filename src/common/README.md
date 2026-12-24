# common —— 公共层

> 索引：[../../docs/README_INDEX.md](../../docs/README_INDEX.md) ｜ 上层：[../README.md](../README.md)

## 职责

放**所有业务模块都可能用、但自身不依赖任何业务模块**的代码。对齐 sserver 的 `src/common/`，但按本项目实际规模精简：

| sserver 的 common | 本项目 | 原因 |
| --- | --- | --- |
| `log/` | `log/` | 保留：唯一日志实现 |
| `model/` | `model/` | 保留：全局数据结构 |
| `time/` | 合入 `util/` | 只有时间格式化和帧率计时 |
| `net/` | 不设 | 网络收发全在 `transport/webu.cpp` 内 |
| `concurrency/` | 不设 | 只有 2+1 类线程，锁集中在 `FrameHub`、交接用原子量 |
| `metrics/` | 不设 | 无指标上报 |

## 目录

| 子目录 | README | 文件 | 内容 |
| --- | --- | --- | --- |
| `log/` | [log/README.md](log/README.md) | `spdlog.hpp/.cpp` | `Logger::init/getLogger/shutdown` + `LOGE/LOGW/LOGI/LOGD` |
| `model/` | [model/README.md](model/README.md) | `motion.hpp` | `ctx_image_data` / `ctx_ring_slot` / 前向声明 / `g_app` / `CAPTURE_*` |
| `util/` | [util/README.md](util/README.md) | `util.hpp/.cpp` | 时间格式化、建目录、脚本钩子、文件名、`util_clamp` |

## 依赖约束（重要）

```
common/*  ──include──▶  config/config.h
common/*  ──include──▶  common/*         （同层可以互相 include）
common/*  ✘ 不得 include ──▶  modules/*
```

- `motion.hpp` 是全项目最底层的头：它只 include `<cstdint>` / `<ctime>` / `<string>` / `<vector>` / `config.h` / `spdlog.hpp`。
- 所有模块通过 `#include "motion.hpp"` 间接拿到日志宏和全局结构，因此 `LOGI(...)` 到处可用。
- 如果哪天 `common/` 里需要 include `modules/` 的头文件，说明分层错了，应该把那段逻辑上移到 `modules/`。

## 全局符号速查

| 符号 | 定义处 | 用途 |
| --- | --- | --- |
| `g_app` | `src/app/motion.cpp`（声明在 `common/model/motion.hpp`） | 全局应用指针，目前只赋值 |
| `FrameHub g_hub` | `src/modules/transport/webu.cpp`（声明在 `webu.hpp`） | 相机线程 ↔ MHD 线程的最新帧交接；**不属于 common**，见 [transport](../modules/transport/README.md) |
| `LOGE/LOGW/LOGI/LOGD` | `common/log/spdlog.hpp` | printf 风格日志，`CFG_LOG_LEVEL` 控制编译期上限 |
| `CAPTURE_SUCCESS` / `CAPTURE_FAILURE` | `common/model/motion.hpp` | 保留常量，当前实现用 `bool` 返回值 |

## 阅读顺序

`model/motion.hpp` → `log/spdlog.hpp` → `util/util.hpp`。三个头都很短，看一遍就知道全项目共用的东西有哪些。
