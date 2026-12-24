# app —— 程序入口与生命周期

> 索引：[../../docs/README_INDEX.md](../../docs/README_INDEX.md) ｜ 上层：[../README.md](../README.md)

## 职责

`src/app/` 只做「进程级」的事，不含任何图像处理：

- 注册信号、把异步信号转成主循环里的分发动作；
- （可选）守护进程化；
- 按固定顺序初始化/反初始化各模块；
- 启动相机线程，之后主线程只做信号分发与看门狗。

对应 sserver 里的 `main.cpp` + `AppBootstrap.cpp/.h`，本项目合并进一个文件。

## 文件清单

| 文件 | 行数级 | 内容 |
| --- | --- | --- |
| `motion.cpp` | ~213 | `main`、`cls_motapp`、信号处理器、`g_app` 全局指针 |

## 启动链（严格顺序）

```text
main
 ├─ setup_signals()                  sigaction 注册多信号
 ├─ g_app = &app
 └─ do {
      cls_motapp::init()
        ├─ Logger::init(CFG_LOG_FILE)          日志（控制台 + 滚动文件）
        ├─ [CFG_DAEMON] daemonize()           fork + setsid + /dev/null
        ├─ util_mkdir_p(CFG_TARGET_DIR)       建输出目录
        ├─ cam_.init()                        V4L2 首帧 + 建背景 + 分配缓冲
        ├─ web_.reset(new cls_webu(&cam_)); web_->startup()   MHD 监听
        └─ cam_.handler_startup()             起 std::thread 跑 handler()
      cls_motapp::loop()                      200ms 轮询：信号 + 看门狗
      cls_motapp::deinit()                    handler_shutdown → Web → Logger
    } while (consume_restart());              SIGHUP 时重新 init
```

**为什么 daemonize 在 `cam_.init()` 之前**：`fork()` 之后只有调用线程存活，若相机线程或 MHD 线程已经起来，子进程里会残留不完整的线程状态。日志要先起来，因为后续所有步骤都打日志。

**为什么不 `chdir("/")`**：`CFG_TARGET_DIR` 是相对路径 `./media`，切到根目录会写错地方。

## 信号表

| 信号 | handler 里做什么 | `on_signal()` 里做什么 |
| --- | --- | --- |
| `SIGALRM` | `g_motsignal = SIG_ALRM` | `cam_.snapshot_now()` 立即抓拍 |
| `SIGUSR1` | `g_motsignal = SIG_USR1` | `cam_.force_event_end()` 强制结束事件 |
| `SIGHUP` | `g_motsignal = SIG_HUP` | `g_stop=1; restart_=true` → `deinit` + 重新 `init` |
| `SIGINT` / `SIGQUIT` / `SIGTERM` | 置 `SIG_INT/QUIT/TERM` | `g_stop=1` 退出 |
| `SIGCHLD` | `sigchild_handler` + `SA_NOCLDWAIT` | 自动回收脚本子进程 |
| `SIGPIPE` | 同上（忽略） | 防止浏览器断开写 socket 时杀掉进程 |

信号处理器只写 `volatile sig_atomic_t`，**所有实际动作都在主循环里做**（异步信号安全）。
`SA_RESTART` 让被信号打断的系统调用自动重启；本实现用 `poll` 超时规避卡死的 ioctl，因此不需要原项目的 `SIGVTALRM` 打断机制。

命令示例：

```bash
pid=$(pidof motion_slim2)
kill -ALRM $pid ; kill -USR1 $pid ; kill -HUP $pid ; kill -TERM $pid
```

## 主循环与看门狗

```text
loop(): 每 200ms
  ├─ g_motsignal != SIG_NONE → on_signal() → 清标志
  ├─ cam_.frame_count() 变化 → 刷新 last_change（喂狗）
  └─ 超过 CFG_WATCHDOG_TMO 秒没有新帧
       → LOGW + cam_.request_restart()（原子标志，相机线程下一帧 reconnect()）
```

`frame_count()` 由相机线程 `prepare()` 每帧递增，是唯一的跨线程心跳。相机线程卡在设备里时，主线程据此请求重连。

## `cls_camera` 的跨线程接口（本层唯一会调的）

| 方法 | 从哪调 | 作用 |
| --- | --- | --- |
| `init()` / `handler_startup()` / `handler_shutdown()` | 主线程 | 生命周期 |
| `frame_count()` / `running()` | 主线程 | 心跳与状态 |
| `snapshot_now()` | 主线程（SIGALRM） | 置抓拍标志 |
| `force_event_end()` | 主线程（SIGUSR1） | 置结束标志 |
| `request_restart()` | 主线程（看门狗） | 置重连标志 |

全部是「写原子量」，相机线程用 `exchange(false)` 消费一次，没有锁。

## 关键实现约定

- `init()` 必须**幂等**：`cls_camera::init()` 开头会重置事件/暂停/计数/所有原子标志，以支持 `SIGHUP` 重新初始化。
- `deinit()` 顺序：`handler_shutdown()`（join 相机线程）→ `web_.reset()`（停 MHD）→ `Logger::shutdown()`。反过来会用到已释放的对象。
- Web 启动失败只打 `WRN`，检测继续跑（HTTP 是可选功能）。
- `g_app` 全局指针目前只赋值、未被其它模块读取，保留给将来扩展。

## 相关配置

`CFG_DAEMON`、`CFG_WATCHDOG_TMO`、`CFG_LOG_FILE`、`CFG_LOG_LEVEL`、`CFG_TARGET_DIR`、`CFG_WIDTH`、`CFG_HEIGHT`、`CFG_FRAMERATE`、`CFG_WEB_PORT` —— 见 [../../config/README.md](../../config/README.md)。

## 读代码顺序

`main` → `setup_signals` → `cls_motapp::init` → `loop` → `on_signal` → `daemonize` → `deinit`。
然后去 [../modules/capture/README.md](../modules/capture/README.md) 看相机线程到底在做什么。
