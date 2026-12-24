# common/util —— 工具函数

> 上层：[../README.md](../README.md) ｜ 索引：[../../../docs/README_INDEX.md](../../../docs/README_INDEX.md)

## 职责

从原项目 `util.cpp` 里保留下来的**必要部分**：时间格式化、建目录、脚本钩子、输出文件名、像素钳位。不依赖任何业务模块，对应 sserver `common/time/` + 杂项工具。

## 文件清单

| 文件 | 内容 |
| --- | --- |
| `util.hpp` | 5 个函数声明 |
| `util.cpp` | 实现 |

## 对外接口

| 函数 | 作用 | 主要调用方 |
| --- | --- | --- |
| `std::string util_strftime(const char *fmt, const struct timespec *ts)` | 按格式串生成本地时间字符串；`ts==nullptr` 用当前时间 | `util_event_name` |
| `bool util_mkdir_p(const std::string &path)` | 逐级创建目录（支持 `./media` 这种相对路径） | `cls_motapp::init` |
| `void util_exec_command(const char *cmd, const char *arg)` | 执行脚本钩子，命令后拼 ` &` 后台运行；`cmd` 为空直接返回 | `cls_camera::start_event` / `actions_event` / 强制结束 |
| `uint8_t util_clamp(int v)` | 把整数夹到 `[0,255]` | `video_convert.cpp` 的 YUV↔RGB 换算 |
| `std::string util_event_name(const char *prefix, const char *ext, int event_no, int seq)` | 生成输出文件名 | 存图、录像、快照 |

## 文件名规则

```text
{CFG_TARGET_DIR}/{prefix}-{YYYYMMDDHHMMSS}-e{事件号:03d}-{序号:04d}{ext}
```

例：

```text
./media/movie-20261112103015-e001-0005.mkv
./media/pic-20261112103015-e001-0006.jpg
./media/snapshot-20261112103102-e000-0007.jpg     ← 快照 event_no 传 0
```

- `prefix`：`movie` / `pic` / `snapshot` / `timelapse`。
- `ext`：`"." CFG_MOVIE_CONTAINER`（默认 `.mkv`）或 `.jpg`。
- `seq` 来自 `cls_camera::file_seq_`，每次产文件前 `++`，保证同一秒内也不重名。

## 关键实现细节

- `util_exec_command` 用 `std::system("cmd arg &")`：脚本在后台跑，不阻塞相机线程；`SIGCHLD` 由 `src/app/motion.cpp` 的 `sigchild_handler` + `SA_NOCLDWAIT` 自动回收。
- `util_mkdir_p` 只处理 `/` 分隔符（Linux 目标平台），逐段 `mkdir(0755)` 忽略已存在错误，最后 `stat` 确认是目录。
- `util_strftime` 用 `localtime_r`（Windows 分支走 `localtime`），`util.hpp` 里带 `struct timespec` 前置声明，来自 `motion.hpp` 的 `<ctime>`。
- `util_event_name` 的时间戳取**当前时间**而非帧时间戳，所以同一事件的多张图片时间戳可能不同秒，靠 `seq` 区分顺序。

## 相关配置

`CFG_TARGET_DIR`、`CFG_MOVIE_CONTAINER`、`CFG_ON_EVENT_START` / `CFG_ON_EVENT_END` / `CFG_ON_MOVIE_START` / `CFG_ON_MOVIE_END` / `CFG_ON_PICTURE_SAVE` 等脚本钩子 —— 见 [../../../config/README.md](../../../config/README.md)。

## 安全提示

脚本钩子内容写死在 `config.h`，不接收网页输入，因此不存在命令注入面；但 `system()` 会起 shell，若将来把钩子改成可配置，必须做参数转义。
