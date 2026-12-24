# modules/detect —— 运动检测

> 上层：[../README.md](../README.md) ｜ 架构：[../../../docs/src_architecture_overview.md](../../../docs/src_architecture_overview.md)

## 职责

把一帧 YUV420P 的 **Y 平面**与参考帧比较，算出「变化像素数」`diffs`，交给 `capture` 的事件状态机判定。
对应 sserver 里没有独立成层的检测部分（本项目单独拆出 `detect`，因为它是纯算法、无 I/O、可独立理解）。

**铁律：`diff()` 只算 `diffs`，不做判定。** 判不判运动、开不开事件，由 `cls_camera::actions_motion()` 用 `diffs > threshold` 决定。

## 文件清单

| 文件 | 内容 |
| --- | --- |
| `alg.hpp` | `cls_alg` 声明与成员 |
| `alg.cpp` | 帧差、去噪、连通域、噪声/阈值调优、智能掩码、背景更新 |

## 对外接口（`cls_camera` 调用）

| 方法 | 调用位置 | 作用 |
| --- | --- | --- |
| `cls_alg(w,h)` / `reset(const uint8_t *y)` | `init()` / 重连 | 分配缓冲、用首帧建背景 |
| `int diff(const uint8_t *y)` | `detection()` | 返回去噪后的 `diffs` |
| `noise_tune(const uint8_t *y)` | `tuning()` | 每秒静止期校准 `noise_` |
| `threshold_tune()` | `tuning()` | 阈值自适应（默认关） |
| `tune_smartmask()` | `tuning()` | 更新长期掩码记忆 |
| `ref_frame_update(const uint8_t *y)` | `tuning()` | 慢速更新参考帧 |
| 访问器 `noise() / threshold() / threshold_maximum() / skip_frames() / clear_skip() / motion_map()` | 各处 | 读运行态 |

## `diff()` 流水线

```text
逐像素 d = |ref_[i] - y[i]|，motion_[i] = (d > noise_) ? 255 : 0，累计 diffs
   │
   ├─ lightswitch：diffs > w*h*CFG_LIGHTSWITCH_PERCENT/100
   │     → 整屏突变（开灯/遮挡）：ref_ 换成当前帧、skip_frames_ = CFG_LIGHTSWITCH_FRAMES、返回 0
   ├─ threshold_maximum：diffs > 上限（0 时自动 w*h*3/2）
   │     → 同样重建背景返回 0
   ├─ 智能掩码：smartmask_[i] > 20 的像素 motion_[i] = 0   ← 必须在 despeckle 之前
   └─ despeckle(diffs)：按 CFG_DESPECKLE_FILTER="EedDl" 逐字符执行
         E 9邻域腐蚀 → e 十字腐蚀 → d 十字膨胀 → D 9邻域膨胀 → l 连通域
         'l' 时若最大连通块 < CFG_MIN_BLOB_SIZE 则整帧清零、diffs=0
         最后重新统计 motion_ 中非 0 像素数作为返回的 diffs
```

**智能掩码为什么要在 `despeckle` 之前**：早期版本在 `tune_smartmask()` 里清 `motion_`，那时本帧 `diffs` 已算完，清零完全无效。现在改在 `diff()` 内、`despeckle` 之前执行，`tune_smartmask()` 只负责更新长期记忆。

## 三个量的分工（必背）

| 量 | 含义 | 谁改 |
| --- | --- | --- |
| `noise_` | 单像素差分容差，`|ref-cur| > noise` 才算变化点 | `noise_tune()`，可升可降，硬地板 4、上限 255 |
| `diffs` | 本帧变化像素总数（去噪后） | `diff()` 每帧算 |
| `threshold_` | 整帧门限，`diffs > threshold` 才判运动 | `threshold_tune()`，只降不升（`CFG_THRESHOLD_TUNE=0` 时不动） |

`threshold_maximum_`：整屏突变上限，`CFG_THRESHOLD_MAXIMUM=0` 时取 `w*h*3/2`。

## 调优与背景更新（`tuning()` 里的顺序）

```text
detection()  ← 用旧 noise_ 算本帧 diffs
tuning()
  ├─ noise_tune()      每秒一次，条件：!detecting_motion_ && diffs <= threshold
  ├─ threshold_tune()  默认关
  ├─ tune_smartmask()  非事件期累积 motion_ → smartmask_buf_，每 period 帧结算一次
  └─ ref_frame_update() 每帧
```

`ref_frame_update()` 是原项目 `ref_dyn` 观察期逻辑：

- `threshold_ref = max(1, noise_*20/100)`，`accept_timer = CFG_STATIC_OBJECT_TIME * CFG_FRAMERATE`；
- 差值 ≤ `threshold_ref` → 认为缓慢光照漂移，`ref_ = y` 直接跟随；
- 差值大且 `ref_dyn_ == 0` → 置 1，给观察期（新出现的像素先别急着当背景）；
- `ref_dyn_ > accept_timer` → 停够久，承认是背景，`ref_ = y`；
- 仍是运动像素 → `++ref_dyn_`，继续排除在背景外；
- 否则 → 半速融合 `ref_ = (ref_ + y)/2`。

**为什么必须先 `diff()` 后 `ref_frame_update()`**：顺序反了等于「当前帧减自己」，`diffs` 恒为 0，检测彻底失效。

## 智能掩码

`CFG_SMART_MASK_SPEED=5` 时启用。结算周期 `period = 5*CFG_FRAMERATE*(11-speed)` 帧：
每帧运动像素 `smartmask_buf_[i] += 5`；到期后 `d = smartmask_buf_[i] / (CFG_FRAMERATE*(11-speed))`，
`smartmask_[i] = min(80, smartmask_[i] + d)`，余数留到下一轮。
`smartmask_ > 20` 的像素在下一帧 `diff()` 里被屏蔽——用于抑制「树影、屏幕刷新」这类长期反复运动的区域。

## 缓冲（全部 `w*h` 大小，Y 平面粒度）

| 成员 | 类型 | 用途 |
| --- | --- | --- |
| `ref_` | `uint8_t` | 参考帧 Y 平面 |
| `ref_dyn_` | `uint16_t` | 每像素变化持续帧数 |
| `motion_` / `tmp_` | `uint8_t` | 运动图（0/255）与形态学乒乓缓冲 |
| `smartmask_` | `uint8_t` | 长期记忆（0~80） |
| `smartmask_buf_` | `uint16_t` | 短期积分 |

## 相关配置

`CFG_NOISE_LEVEL`、`CFG_NOISE_TUNE`、`CFG_THRESHOLD`、`CFG_THRESHOLD_MAXIMUM`、`CFG_THRESHOLD_TUNE`、
`CFG_DESPECKLE_FILTER`、`CFG_MIN_BLOB_SIZE`、`CFG_SMART_MASK_SPEED`、`CFG_LIGHTSWITCH_PERCENT`、
`CFG_LIGHTSWITCH_FRAMES`、`CFG_STATIC_OBJECT_TIME`、`CFG_FRAMERATE` —— 见 [../../../config/README.md](../../../config/README.md)。

调参经验见 [../../../docs/start.md](../../../docs/start.md) 的排错表。

## 读代码顺序

`alg.hpp`（成员）→ `alg.cpp::diff()` → `despeckle()` / `morph()` / `largest_blob()` → `noise_tune()` →
`tune_smartmask()` → `ref_frame_update()` → `reset()`。
配合上一层的 [../capture/README.md](../capture/README.md) 里 `detection()` / `tuning()` 的调用位置一起看。

## 与原项目的差异

精简掉了 `diff_fast` 快速预筛、四种 `diff_*` 掩码组合、`location()` 目标定位、`algsec` 次级检测、
`mask_privacy` 隐私掩码 / 固定掩码文件、`areadetect` 九宫格。保留的是主链路：帧差 → 形态学去噪 →
连通域 → 噪声调优 → 智能掩码 → `ref_dyn` 背景更新 → 整屏突变保护。
