# src —— 分层总览

> 文档索引：[../docs/README_INDEX.md](../docs/README_INDEX.md) ｜ 整体框架：[../docs/src_architecture_overview.md](../docs/src_architecture_overview.md)

## 职责

`src/` 放全部源码，按「入口 / 公共 / 业务模块」三层组织，对齐低延迟视频流系统（sserver）的 `app / common / modules` 划分。

```text
src/
├── app/                 入口：main、信号、守护进程、启动链、主循环
├── common/              公共层：日志、全局数据结构、工具函数
│   ├── log/
│   ├── model/
│   └── util/
└── modules/             业务模块（单向被 capture 中枢调用）
    ├── capture/         V4L2 采集 + 每帧循环 + 事件状态机 + 时段
    ├── detect/          帧差检测算法
    ├── encoding/        JPEG 存图 + MKV/H.264 录像
    └── transport/       HTTP / MJPEG 服务
```

## 依赖方向（单向，别写反）

```text
app ──▶ modules ──▶ common / config
```

- `common/*` 与 `config/` **不 include 任何 `modules/` 头文件**。
- 模块之间由 `capture` 主动调用 `detect` / `encoding`，`transport` 只通过 `FrameHub`（全局最新帧）与相机线程交换数据、通过 `cls_camera` 的原子量接口接收网页动作。
- 跨模块调用链统一写在 [架构总览](../docs/src_architecture_overview.md)，各模块 README 只写自己的事。

## 构建方式

根 `Makefile` 的 `DIRS` 列出所有分层目录：

```make
DIRS := src/app src/common/log src/common/model src/common/util \
        src/modules/capture src/modules/detect \
        src/modules/encoding src/modules/transport
INCLUDES := -Iconfig $(addprefix -I,$(DIRS))
SOURCES  := $(foreach d,$(DIRS),$(wildcard $(d)/*.cpp))
```

所以源码里可以直接 `#include "config.h"`、`#include "motion.hpp"` 而不带相对路径。**新增目录时必须在 `DIRS` 加一行**，否则该目录的 `.cpp` 不参与编译。

## 各目录 README

| 目录 | README | 内容 |
| --- | --- | --- |
| `app/` | [app/README.md](app/README.md) | 启动链、信号表、守护进程、看门狗 |
| `common/` | [common/README.md](common/README.md) | 公共层总览 |
| `common/log/` | [common/log/README.md](common/log/README.md) | spdlog 唯一日志 |
| `common/model/` | [common/model/README.md](common/model/README.md) | 全局结构与前向声明 |
| `common/util/` | [common/util/README.md](common/util/README.md) | 时间/目录/脚本/文件名 |
| `modules/` | [modules/README.md](modules/README.md) | 业务模块划分 |
| `modules/capture/` | [modules/capture/README.md](modules/capture/README.md) | 核心：每帧循环与事件状态机 |
| `modules/detect/` | [modules/detect/README.md](modules/detect/README.md) | 帧差检测 |
| `modules/encoding/` | [modules/encoding/README.md](modules/encoding/README.md) | 存图与录像 |
| `modules/transport/` | [modules/transport/README.md](modules/transport/README.md) | HTTP / MJPEG |

配套：[../config/README.md](../config/README.md)（参数）｜ [../docs/start.md](../docs/start.md)（编译运行）｜ [../tests/README.md](../tests/README.md)（冒烟清单）

## 新增模块的流程

1. 在 `src/modules/` 下建目录，放 `.hpp` / `.cpp`。
2. `Makefile` 的 `DIRS` 加一行。
3. 新建该目录 `README.md`（职责 / 文件清单 / 对外接口 / 配置项）。
4. 在本表、[docs/README_INDEX.md](../docs/README_INDEX.md)、[docs/src_architecture_overview.md](../docs/src_architecture_overview.md) 的分层图里登记。
5. 若模块需要参数，在 `config/config.h` 加宏并更新 [config/README.md](../config/README.md)。
