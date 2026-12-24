# modules/encoding —— 图片与录像输出

> 上层：[../README.md](../README.md) ｜ 架构：[../../../docs/src_architecture_overview.md](../../../docs/src_architecture_overview.md)

## 职责

把相机线程的 YUV420P 帧变成**磁盘上的文件**。对应 sserver 的 `modules/encoding`，但输出目标不同：
sserver 是实时编码后交给 transport 推流，本项目是「事件驱动落盘」+「按需压 JPEG 给 HTTP」。

两个类互不依赖，都由 `cls_camera` 直接调用：

| 类 | 输出 | 触发时机 |
| --- | --- | --- |
| `cls_picture` | `.jpg` 文件 / 内存 JPEG | 事件开场、事件期间每 `CFG_FRAMERATE` 帧、抓拍、`webu_frame()` 推流 |
| `cls_movie` | `.mkv`（H.264）文件 | 事件开场 start → 期间逐帧 write → 结束/切片 stop |

## 文件清单

| 文件 | 内容 |
| --- | --- |
| `picture.hpp/.cpp` | `cls_picture`：YUV420P → RGB24 → libjpeg |
| `movie.hpp/.cpp` | `cls_movie`：FFmpeg avcodec/avformat 封装 |

## 一、`cls_picture`

```cpp
bool encode(const uint8_t *yuv, int quality, std::vector<uint8_t> &jpeg);
bool save(const uint8_t *yuv, const std::string &path);
bool save_jpeg(const std::vector<uint8_t> &jpeg, const std::string &path);
```

- `encode()`：`conv_yuv420p_to_rgb()`（在 `capture/video_convert.cpp`）转 RGB24 → `jpeg_mem_dest()` 内存压缩 →
  质量由调用方给（`CFG_PICTURE_QUALITY` 存盘 / `CFG_WEB_QUALITY` 推流）→ 结果放进 `jpeg`。
- `save()` = `encode()` + `save_jpeg()`；`save_jpeg()` 用 `fopen("wb")` 写盘并校验 `fwrite` 字节数。
- **同一个编码器同时服务两件事**：落盘图片和 MJPEG 推流的帧，避免两套 JPEG 代码。

## 二、`cls_movie`

```cpp
bool start(const std::string &path, int w, int h, int fps);
bool write(const uint8_t *yuv);
void stop();
bool running() const;
```

`start()`（`#if CFG_MOVIE_OUTPUT` 编译期开关）：

1. 先 `stop()` 保证干净；`avformat_alloc_output_context2()` 按 `CFG_MOVIE_CONTAINER`（mkv）建上下文。
2. 选编码器：优先 `libx264`（带 `preset=ultrafast` / `tune=zerolatency`），退 `AV_CODEC_ID_H264`，再退 `MPEG4`。
3. `avformat_new_stream` + `avcodec_alloc_context3`：`YUV420P`、`time_base = 1/fps`、
   `bit_rate = CFG_MOVIE_BPS`、`gop_size = CFG_MOVIE_GOP`、`max_b_frames = 0`（实时优先）。
4. `avcodec_open2` → `avcodec_parameters_from_context` → `avio_open` → `avformat_write_header`。
5. `av_frame_alloc()` 只建帧结构、设 `linesize`（Y=w、U/V=w/2），**不分配像素内存**——`write()` 时直接把
   `data[0..2]` 指向调用方的 YUV420P 缓冲（零拷贝）。
6. `gop_cnt = CFG_MOVIE_GOP - 1`，保证首帧即关键帧；`running = true`。

`write()`：

```text
frame->data[0]=yuv, [1]=yuv+w*h, [2]=yuv+w*h+w*h/4
frame->pts = pts++
++gop_cnt；达到 CFG_MOVIE_GOP → pict_type=I + KEY 标志，否则 P
avcodec_send_frame → 循环 avcodec_receive_packet
  → av_packet_rescale_ts → av_write_frame → av_packet_unref
```

`stop()`（**最容易出错的一步**）：

```text
若 running：
  avcodec_send_frame(nullptr)          ← 触发排空，编码器内部可能囤了几帧
  循环 receive_packet + av_write_frame 直到 AVERROR_EOF
  av_write_trailer(oc)                 ← 写文件尾，不写就是坏文件
  avio_closep / av_frame_free / av_packet_free / avcodec_free_context / avformat_free_context
running=false
```

所以必须用 `SIGTERM` / `Ctrl+C` 优雅退出；`kill -9` 会留下打不开的录像。

## 三、文件名与调用位置

文件名统一由 `util_event_name("movie"|"pic", ext, event_no_, ++file_seq_)` 生成，落在 `CFG_TARGET_DIR`：

```text
./media/movie-20261112103015-e001-0005.mkv
./media/pic-20261112103015-e001-0006.jpg
```

| 场景 | `cls_camera` 里的调用 |
| --- | --- |
| 事件开场 | `movie_->start(...)` → 补写 `CFG_PRE_CAPTURE` 帧 → `picture_->save(...)` 开场图 |
| 事件期间 | 每帧 `movie_->write(cur_)`；每 `CFG_FRAMERATE` 帧 `picture_->save(...)` |
| 超时切片 | `slice_movie()`：`stop()` + `start()` 新文件 |
| 事件结束 | `postcap_` 归零 → `movie_->stop()` |
| 抓拍 | `snapshot()`：`picture_->save(cur_, "snapshot-...jpg")` |
| 推流 | `webu_frame()`：`picture_->encode(cur_, CFG_WEB_QUALITY, jpeg)` → `g_hub.publish(jpeg)` |

## 四、依赖与注意

- `movie.cpp` 是**唯一** include FFmpeg 头的文件；`picture.cpp` / `video_convert.cpp` 是**唯一** include `<jpeglib.h>` 的文件。
- `cls_movie` 内部状态由 `Impl`（pimpl）持有，只在相机线程访问，无锁。
- 事件录像与 `timelapse()` 共用同一个 `movie_` 对象；`CFG_TIMELAPSE_INTERVAL=0` 时 timelapse 编译期剔除，
  若将来打开，需要先给 timelapse 独立的 `cls_movie` 实例，否则会和事件录像抢同一个文件。
- `CFG_MOVIE_OUTPUT=0` 时 `start()` 直接返回 false，`running()` 为 false：预录/写帧全部跳过，事件仍会记录日志与图片。

## 五、相关配置

`CFG_MOVIE_OUTPUT`、`CFG_MOVIE_CONTAINER`、`CFG_MOVIE_BPS`、`CFG_MOVIE_GOP`、`CFG_MOVIE_MAX_TIME`、
`CFG_PICTURE_OUTPUT`、`CFG_PICTURE_QUALITY`、`CFG_WEB_QUALITY`、`CFG_FRAMERATE`、`CFG_TARGET_DIR` ——
见 [../../../config/README.md](../../../config/README.md)。

## 六、读代码顺序

`picture.cpp::encode()` → `movie.cpp::start()` → `write()` → `stop()`。
配合 [../capture/README.md](../capture/README.md) 的 `start_event()` / `actions_event()` 和
[../../../docs/start.md](../../../docs/start.md) 的录像验证一起看。
