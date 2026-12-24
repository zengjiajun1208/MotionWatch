# config —— 唯一参数来源

> 索引：[../docs/README_INDEX.md](../docs/README_INDEX.md) ｜ 快速开始：[../docs/start.md](../docs/start.md)

## 职责

对应 sserver 的 `src/config/AppConfig.cpp/.h`，但本项目**没有配置对象、没有解析、没有热更新**：
所有参数都是 `config.h` 里的 `#define`，各模块直接 `#include "config.h"` 读宏。

**改参数 = 改 `config.h` + `make`。**

明确不存在的东西：`cls_config`、`edit_set()`、`params_load()`、`process()`、`motion.conf`、
命令行解析、`config_dir`、网页改配置、`check_config()` 热更新、`v4l2_params` 控件解析。

## 文件清单

| 文件 | 内容 |
| --- | --- |
| `config.h` | 10 组宏，约 114 行，唯一需要改的文件 |

`Makefile` 用 `-Iconfig` 让所有模块能写 `#include "config.h"`。

## 参数分组速查

### 1. 系统（`CFG_LOG_*` / `CFG_DAEMON` / `CFG_*TMO`）

| 宏 | 默认 | 说明 |
| --- | --- | --- |
| `CFG_LOG_FILE` | `./motion_slim2.log` | 滚动日志路径 |
| `CFG_LOG_LEVEL` | `3` | 1=ERR 2=+WRN 3=+INF 4=+DBG，编译期裁剪 |
| `CFG_TARGET_DIR` | `./media` | 图片/录像输出目录（相对路径，守护进程不 `chdir("/")`） |
| `CFG_DAEMON` | `0` | 1=`fork+setsid` 守护进程 |
| `CFG_WATCHDOG_TMO` | `30` | 主线程看门狗：多少秒无新帧就请求重连 |
| `CFG_DEVICE_TMO` | `15` | 采集连续失败多少秒触发重连（代码里乘 `CFG_FRAMERATE` 换算成帧数） |
| `CFG_RECONNECT_SLEEP_SEC` | `5` | 重连前退避秒数 |

### 2. 相机（只 V4L2）

| 宏 | 默认 | 说明 |
| --- | --- | --- |
| `CFG_V4L2_DEVICE` | `/dev/video0` | 设备节点 |
| `CFG_WIDTH` / `CFG_HEIGHT` | `640` / `480` | 期望分辨率（驱动可协商修改） |
| `CFG_FRAMERATE` | `15` | 采集与录像帧率，也用于 `frametiming()` 对齐 |
| `CFG_V4L2_BUFFERS` | `4` | mmap 缓冲数 |
| `CFG_V4L2_FORMAT` | `"YUYV"` | 首选格式，失败自动依次试 `YUYV / MJPG / YU12` |
| `CFG_V4L2_TIMEOUT_MS` | `2000` | `poll()` 超时 |
| `CFG_V4L2_CTRL_COUNT` | `0` | 驱动控件写死为空 |

### 3. 运动检测

| 宏 | 默认 | 说明 |
| --- | --- | --- |
| `CFG_NOISE_LEVEL` | `20` | 单像素差分容差 `noise` 初值 |
| `CFG_NOISE_TUNE` | `1` | 每秒在静止期自动校准一次 |
| `CFG_THRESHOLD` | `3000` | 整帧变化像素数门限（640×480 的约 1%） |
| `CFG_THRESHOLD_MAXIMUM` | `0` | 0=自动 `w*h*3/2`，整屏突变上限 |
| `CFG_THRESHOLD_TUNE` | `0` | 阈值自适应（关） |
| `CFG_DESPECKLE_FILTER` | `"EedDl"` | 形态学去噪 + 连通域 |
| `CFG_MIN_BLOB_SIZE` | `64` | 连通域面积下限 |
| `CFG_SMART_MASK_SPEED` | `5` | 智能掩码速度，0=关 |
| `CFG_LIGHTSWITCH_PERCENT` | `40` | 整屏突变判定百分比 |
| `CFG_LIGHTSWITCH_FRAMES` | `5` | 突变后跳过的帧数 |
| `CFG_MINIMUM_MOTION_FRAMES` | `3` | 连续几帧有运动才触发事件（防抖） |
| `CFG_STATIC_OBJECT_TIME` | `15` | 静止物体被吸收进背景的秒数 |
| `CFG_EVENT_GAP` | `15` | 静默多少秒判定事件结束 |
| `CFG_PRE_CAPTURE` | `3` | 事件开场回溯预录帧数 |
| `CFG_POST_CAPTURE` | `10` | 事件结束后补录帧数 |
| `CFG_RING_SIZE` | `30` | 环形缓冲槽数 |
| `CFG_AREA_DETECT` | `""` | 保留参数，当前无实现 |

### 4. 定时任务

`CFG_PAUSE = "schedule"`（`on`=常暂停 / `off`=常检测 / `schedule`=按时段）。
`CFG_SCHEDULE_TABLE` 是 **7 天 × {启用, 起始时, 起始分, 结束时, 结束分}** 的常量表，顺序「日一二三四五六」，默认全天启用。`schedule.cpp` 直接读它，不解析字符串。

### 5. 图片输出

`CFG_PICTURE_OUTPUT="on"`（`off/on/first/best/center`，精简实现把非 `off` 一律按 `on` 处理）、
`CFG_PICTURE_QUALITY=75`、`CFG_SNAPSHOT_INTERVAL=0`（关）、`CFG_TIMELAPSE_INTERVAL=0`（关，编译期剔除 `timelapse()`）。

### 6. 录像输出

`CFG_MOVIE_OUTPUT=1`、`CFG_MOVIE_CONTAINER="mkv"`、`CFG_MOVIE_BPS=400000`、`CFG_MOVIE_GOP=15`、
`CFG_MOVIE_MAX_TIME=120`（超时切片秒数）、`CFG_MOVIE_QUALITY`、`CFG_MOVIE_ALL_FRAMES`、`CFG_MOVIE_FILENAME` 为保留参数。

### 7. HTTP / MJPEG

`CFG_WEB_PORT=8080`、`CFG_WEB_BOUNDARY="BoundaryString"`、`CFG_WEB_STREAM_FPS=10`、`CFG_WEB_QUALITY=70`、
`CFG_STREAM_MOTION=0`（无事件降到 `CFG_STREAM_MOTION_FPS=1`）、`CFG_WEB_AUTH=0`（保留参数，当前 `webu.cpp` 未实现 Basic 认证）。

### 8. 网页动作

`CFG_WEB_ACTION_PAUSE / SNAPSHOT / RESTART / EVENT = 1`；`CFG_WEB_ACTION_CONFIG = 0` 恒关（配置写死，不允许网页改）。

### 9. 脚本钩子

`CFG_ON_EVENT_START` / `ON_EVENT_END` / `ON_PICTURE_SAVE` / `ON_MOVIE_START` / `ON_MOVIE_END` /
`ON_MOTION_DETECTED` / `ON_CAMERA_LOST` / `ON_CAMERA_FOUND`，空字符串 = 不执行。
当前代码调用到的：`ON_EVENT_START`、`ON_EVENT_END`、`ON_MOVIE_START`、`ON_MOVIE_END`。

### 10. 文字叠加

`CFG_TEXT_EVENT` 保留（draw 模块已删），仅作事件 ID 格式参考。

## 宏 vs 运行态成员

**不是所有东西都能写成宏。** 以下值初值来自宏、运行期会被修改，因此仍是对象成员：

| 运行态 | 初值 | 谁改它 |
| --- | --- | --- |
| `cls_alg::noise_` | `CFG_NOISE_LEVEL` | `noise_tune()` |
| `cls_alg::threshold_` | `CFG_THRESHOLD` | `threshold_tune()` |
| `cls_camera::pause_` | `false` | `check_schedule()` / `toggle_pause()` |
| `cls_camera::frame_skip_` | `0` | `detection()`（lightswitch 跳帧） |
| `event_no_` / `file_seq_` / `postcap_` / `motion_streak_` | `0` | 事件状态机 |

## 改参数的检查清单

1. 改 `config.h` → `make` → 重启程序（没有热更新）。
2. 改分辨率/帧率后确认摄像头支持，且 `CFG_RING_SIZE >= CFG_PRE_CAPTURE + 余量`。
3. 改 `CFG_MOVIE_CONTAINER` 要确认 FFmpeg 有对应 muxer。
4. 改 `CFG_WEB_PORT` 要确认端口未占用。
5. 同步更新本文档对应表格，以及 [../docs/start.md](../docs/start.md) 的调参表。
