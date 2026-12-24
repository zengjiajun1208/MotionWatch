# common/log —— 唯一日志实现

> 上层：[../README.md](../README.md) ｜ 索引：[../../../docs/README_INDEX.md](../../../docs/README_INDEX.md)

## 职责

全项目**只有这一套日志**。原项目里 `logger.cpp` / `MOTION_LOG` 那套已删除；原 `src/spdlog.cpp` 因为引用了不存在的 `Logger.h` 且没进 `Makefile.am`，从未参与构建，本实现修正了这个问题。

## 文件清单

| 文件 | 内容 |
| --- | --- |
| `spdlog.hpp` | `Logger` 类声明、`motion_log::write()`、`LOGE/LOGW/LOGI/LOGD` 宏 |
| `spdlog.cpp` | `Logger::init/getLogger/shutdown` 实现（控制台 + 滚动文件双 sink） |

## 对外接口

```cpp
bool Logger::init(const std::string &filename);          // 幂等，已初始化直接返回 true
std::shared_ptr<spdlog::logger> Logger::getLogger();
void Logger::shutdown();                                 // flush 后释放

LOGE("...%d", x);   // level 1 ERR
LOGW("...%s", s);   // level 2 WRN
LOGI("...%d", n);   // level 3 INF
LOGD("...%d", d);   // level 4 DBG
```

宏是 **printf 风格**（`vsnprintf` 到 2048 字节缓冲，再交给 spdlog 的 `{}` 格式），所以代码里 `"... %d", x` 可以直接用，不用改成 `fmt` 语法。

## 关键实现

- **header-only**：`spdlog.hpp` 里定义了 `SPDLOG_HEADER_ONLY`（`Makefile` 的 `CXXFLAGS` 也带 `-DSPDLOG_HEADER_ONLY` 双保险）。Debian 系 `libspdlog-dev` 默认是动态库，不声明 header-only 会链接报未定义符号。
- **双 sink**：`stdout_color_sink_mt`（控制台）+ `rotating_file_sink_mt`（滚动文件，单文件 10 MiB、最多 3 个）。
- **日志级别**：`logger->set_level(debug)` + `write()` 里 `if (level > CFG_LOG_LEVEL) return;`，由 `config/config.h` 的 `CFG_LOG_LEVEL` 在编译期裁剪。
- **flush**：`flush_on(warn)`，WRN/ERR 立即落盘；`Logger::shutdown()` 再整体 flush 一次，保证退出时日志不丢。
- **格式**：`[%Y-%m-%d %H:%M:%S.%e] [%l] [TID:%t] [%s:%#] %v`。

## 调用方

- `src/app/motion.cpp`：`Logger::init` / `Logger::shutdown`，以及所有启动、信号、看门狗日志。
- 所有模块通过 `#include "motion.hpp"` 间接拿到 `LOGx` 宏，不直接依赖本目录。

## 相关配置

`CFG_LOG_FILE`（默认 `./motion_slim2.log`）、`CFG_LOG_LEVEL`（1=ERR 2=+WRN 3=+INF 4=+DBG）—— 见 [../../../config/README.md](../../../config/README.md)。

## 注意事项

`motion_log::write()` 每次调用都会 `getLogger()`（内部加锁取 `shared_ptr`），并且先格式化到栈上缓冲；高频日志（每帧 DBG）会有开销，所以 DBG 只在排错时通过 `CFG_LOG_LEVEL=4` 打开。
