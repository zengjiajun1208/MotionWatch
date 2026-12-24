# modules/transport —— HTTP / MJPEG 服务

> 上层：[../README.md](../README.md) ｜ 架构：[../../../docs/src_architecture_overview.md](../../../docs/src_architecture_overview.md)

## 职责

对应 sserver 的 `modules/transport`，但**协议不同**：sserver 是 RTP/H.264 低延迟推流；
本项目是 HTTP 拉模式下的 `multipart/x-mixed-replace` MJPEG 流 + 网页动作接口。

本层做三件事：
1. 用 libmicrohttpd 起 HTTP 服务并路由；
2. 维护「最新一帧 JPEG」的跨线程交接（`FrameHub g_hub`）；
3. 把网页动作转成 `cls_camera` 的原子量请求。

## 文件清单

| 文件 | 内容 |
| --- | --- |
| `webu.hpp` | `FrameHub` 定义、`extern g_hub`、`cls_webu` 声明 |
| `webu.cpp` | `MHD` 服务、`answer()` 路由、`reader()` 流式发帧、`completed()` 连接清理、`FrameHub` 实现 |

## 一、路由表

| URL | 方法 | 行为 |
| --- | --- | --- |
| `/` | GET | 返回内嵌首页（`<img src="/stream">` + 动作链接） |
| `/stream`、`/mjpg` | GET | MJPEG 持续流（`multipart/x-mixed-replace; boundary=CFG_WEB_BOUNDARY`） |
| `/static` | GET | 单帧 JPEG；还没有帧时返回 `no frame yet` |
| `/action/snapshot` | GET | `cam->snapshot_now()`（受 `CFG_WEB_ACTION_SNAPSHOT` 控制） |
| `/action/pause` | GET | `cam->toggle_pause()` |
| `/action/restart` | GET | `cam->request_restart()` |
| `/action/event` | GET | `cam->trigger_event()` |

动作全部只是**置一个 `std::atomic<bool>`**，真正执行在相机线程的 `handler()` 里，避免 MHD 线程碰相机内部状态。
`CFG_WEB_ACTION_CONFIG` 恒为 0：配置写死，永不提供改配置的接口。

## 二、帧交接：`FrameHub g_hub`

```cpp
struct FrameHub {
    std::mutex mu;
    std::condition_variable cv;
    std::vector<uint8_t> jpeg;   // 最新一帧（永远只保留一帧，不排队）
    uint64_t seq = 0;            // 每 publish 一次 +1
    int clients = 0;             // 当前 MJPEG 客户端数
    bool stop = false;           // shutdown 时置位，唤醒所有 reader
};
```

| 方向 | 谁 | 做什么 |
| --- | --- | --- |
| 生产 | 相机线程 `cls_camera::webu_frame()` | `clients > 0` 且距上次发布 ≥ `1/CFG_WEB_STREAM_FPS` 秒，才 `picture_->encode()` + `g_hub.publish(jpeg)` |
| 消费 | 每个 `/stream` 连接的 MHD 线程 `reader()` | 在 `cv` 上等到 `seq > last_seq`，锁内把 `jpeg` 拷进本连接自己的 `Conn::buf`，锁外分片发送 |

**按需压帧**：没人看就完全不压 JPEG，这是省 CPU 的关键。
`CFG_STREAM_MOTION=1` 时，非事件期把发布周期降到 `CFG_STREAM_MOTION_FPS`（省带宽）。

## 三、MJPEG 帧格式

`reader()` 每取到一帧，拼成一段：

```text
--BoundaryString\r\n
Content-type: image/jpeg\r\n
Content-Length: <本帧 JPEG 字节数>\r\n
\r\n
<JPEG 二进制数据>\r\n
```

- 响应头 `Content-Type: multipart/x-mixed-replace; boundary=...` + `Cache-Control: no-cache`。
- `MHD_create_response_from_callback(MHD_SIZE_UNKNOWN, 1024, reader, ...)`：长度未知，MHD 反复回调要数据。
- `Conn::pos` 记录本段已发字节，一帧大于 `max` 时分多次回调继续发。
- `last_seq` 保证同一帧不重复发；浏览器收到下一段就替换画面。

**`reader()` 绝不返回 0**：没有新帧时在条件变量上阻塞等待（1 秒超时重试），直到 `g_hub.stop` 或 `seq` 变化。
MHD 里 reader 返回 0 会把连接挂起且无法自动恢复，画面会卡在首帧。退出时返回 `MHD_CONTENT_READER_END_OF_STREAM`。

## 四、连接生命周期

```text
answer() 第一次回调 → new Conn()，con_cls 挂上
/stream 分支 → ++g_hub.clients，创建 callback response
reader() 循环发帧
客户端断开 / shutdown → completed()
   → --g_hub.clients，delete Conn，*con_cls = nullptr
shutdown() → g_hub.stop=true → wake_all() → MHD_stop_daemon()
```

`Impl::answer` 的返回类型用 `MHD_Result` / `int` 条件编译，兼容新旧版 libmicrohttpd。
`MHD_start_daemon` 只用 `MHD_USE_INTERNAL_POLLING_THREAD`（不与已废弃的 `THREAD_PER_CONNECTION` 混用）。

## 五、并发模型

| 角色 | 线程 | 共享数据 | 保护 |
| --- | --- | --- | --- |
| 生产者 | 相机线程 | `jpeg` / `seq` | `g_hub.mu` |
| 消费者 | 每连接一条 MHD 线程 | `jpeg` / `seq` / `clients` / `stop` | `g_hub.mu` + `cv` |
| 网页动作 | MHD 线程 | `cls_camera` 的 4 个原子标志 | `std::atomic` |

**锁内只做 memcpy，慢客户端不阻塞相机线程**：reader 在锁内把帧拷进自己的 `buf`，解锁后再由 MHD 慢慢发。

## 六、相关配置

`CFG_WEB_PORT`、`CFG_WEB_BOUNDARY`、`CFG_WEB_STREAM_FPS`、`CFG_WEB_QUALITY`、`CFG_STREAM_MOTION`、
`CFG_STREAM_MOTION_FPS`、`CFG_WEB_ACTION_*` —— 见 [../../../config/README.md](../../../config/README.md)。
`CFG_WEB_AUTH` / `CFG_WEB_USER` / `CFG_WEB_PASSWORD` 目前是保留参数，`answer()` 未实现 Basic 认证。

## 七、读代码顺序

`webu.hpp`（`FrameHub`）→ `webu.cpp` 顶部 `FrameHub::publish()` → `Impl::answer()` 路由 →
`Impl::reader()` → `Impl::completed()` → `cls_webu::startup/shutdown()`。
配合 [../capture/README.md](../capture/README.md) 的 `webu_frame()` 一起看，正好是生产/消费两端。
背景知识可参考工作区里的 `HTTP 实时视频流服务笔记.txt`。

## 八、与低延迟视频流系统的差异

| 维度 | sserver transport | 本项目 |
| --- | --- | --- |
| 协议 | RTP / H.264（`RtpProtocol.h`、`H264AnnexB.h`） | HTTP `multipart/x-mixed-replace` MJPEG |
| 是否持续推 | 是，全帧常态编码推流 | 否，有客户端才压帧，且按 `CFG_WEB_STREAM_FPS` 限速 |
| 帧间压缩 | 有（I/P 帧） | 无，每帧独立 JPEG，带宽大但延迟低、浏览器零插件 |
| 网络层 | 独立 `common/net` | 由 libmicrohttpd 托管，自己不写 socket |

MJPEG 只适合少量客户端局域网预览；640×480 @10fps 约 3~5 Mbps/客户端。
