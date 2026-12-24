/*
 * motion.cpp —— 程序主入口（参考原项目 motion.cpp）
 *
 * 启动链：setup_signals -> Logger::init(spdlog) -> [可选 daemonize]
 *       -> 建目录 -> cls_camera::init（V4L2 首帧建背景）
 *       -> cls_webu::startup（MHD_start_daemon）
 *       -> cls_camera::handler_startup（分离线程跑每帧循环）
 *       -> 主循环：分发信号 + 看门狗（帧计数停滞超时则重连）
 *       -> 退出：停相机线程、停 Web、flush 日志
 *
 * 信号（与原项目一致）：
 *   SIGALRM -> 所有相机立即抓拍一张快照（cls_camera::snapshot_now）
 *   SIGUSR1 -> 强制结束当前运动事件、停止录像（cls_camera::force_event_end）
 *   SIGHUP  -> 重新加载（配置写死，等价于重启：deinit + 再 init）
 *   SIGINT/SIGQUIT/SIGTERM -> 优雅退出
 *   SIGCHLD/SIGPIPE -> 自动回收子进程 / 忽略（防止 SIGPIPE 杀进程）
 *
 * 配置全部来自 config.h 宏；没有 cls_config、没有配置文件、没有命令行、
 * 没有热更新、没有 config_dir、没有网页写回。
 */
#include "motion.hpp"

#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>

#include <fcntl.h>
#include <signal.h>
#include <unistd.h>
#include <sys/wait.h>

#include "camera.hpp"
#include "config.h"
#include "util.hpp"
#include "webu.hpp"

cls_motapp *g_app = nullptr;

enum MotSignal {
    SIG_NONE = 0, SIG_ALRM, SIG_HUP, SIG_INT, SIG_QUIT, SIG_TERM, SIG_USR1
};

static volatile sig_atomic_t g_motsignal = SIG_NONE;
static volatile sig_atomic_t g_stop = 0;

static void sig_handler(int s) {
    switch (s) {
    case SIGALRM: g_motsignal = SIG_ALRM; break;
    case SIGHUP:  g_motsignal = SIG_HUP;  break;
    case SIGINT:  g_motsignal = SIG_INT;  break;
    case SIGQUIT: g_motsignal = SIG_QUIT; break;
    case SIGTERM: g_motsignal = SIG_TERM; break;
    case SIGUSR1: g_motsignal = SIG_USR1; break;
    default: break;  /* SIGVTALRM 仅用于打断卡死的 ioctl，本实现用 poll 超时规避，忽略 */
    }
}

/* 自动回收子进程，并防止 SIGPIPE 默认行为（客户端断开）杀死进程 */
static void sigchild_handler(int) {
#ifdef WNOHANG
    while (waitpid(-1, nullptr, WNOHANG) > 0) {}
#endif
}

static void setup_signals(void) {
    struct sigaction sa, sc;
    sa.sa_flags = SA_RESTART;            /* 被信号打断的系统调用自动重启 */
    sa.sa_handler = sig_handler;
    sigemptyset(&sa.sa_mask);
    sc.sa_flags = SA_NOCLDWAIT;          /* 内核自动回收僵尸子进程 */
    sc.sa_handler = sigchild_handler;
    sigemptyset(&sc.sa_mask);

    sigaction(SIGCHLD, &sc, nullptr);
    sigaction(SIGPIPE, &sc, nullptr);
    sigaction(SIGALRM, &sa, nullptr);
    sigaction(SIGHUP,  &sa, nullptr);
    sigaction(SIGINT,  &sa, nullptr);
    sigaction(SIGQUIT, &sa, nullptr);
    sigaction(SIGTERM, &sa, nullptr);
    sigaction(SIGUSR1, &sa, nullptr);
}

using Clock = std::chrono::steady_clock;

class cls_motapp {
public:
    bool init() {
        if (!Logger::init(CFG_LOG_FILE)) {
            std::fprintf(stderr, "[ERR] spdlog init failed\n");
        }
        LOGI("==== motion_slim2 starting ====");

        /* 守护进程必须在创建任何线程 / 打开重要 fd 之前 fork */
        if (CFG_DAEMON) daemonize();

        if (!util_mkdir_p(CFG_TARGET_DIR)) {
            LOGE("cannot create target dir %s", CFG_TARGET_DIR);
            return false;
        }
        if (!cam_.init()) return false;

        web_.reset(new cls_webu(&cam_));
        if (!web_->startup()) {
            LOGW("web stream unavailable, detection still running");
        }
        cam_.handler_startup();   /* 分离线程跑每帧循环（参考原项目 handler_startup） */

        LOGI("init done: V4L2 %dx%d @ %d fps, web :%d, pid=%d",
             CFG_WIDTH, CFG_HEIGHT, CFG_FRAMERATE, CFG_WEB_PORT, (int)getpid());
        return true;
    }

    void loop() {
        uint64_t last = 0;
        auto last_change = Clock::now();
        while (!g_stop) {
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
            if (g_motsignal != SIG_NONE) {
                on_signal();
                g_motsignal = SIG_NONE;
            }
            uint64_t cnt = cam_.frame_count();
            if (cnt != last) {
                last = cnt;
                last_change = Clock::now();
                continue;
            }
            if (Clock::now() - last_change >=
                std::chrono::seconds(CFG_WATCHDOG_TMO)) {
                LOGW("watchdog timeout (%d s no new frame), reconnect camera",
                     CFG_WATCHDOG_TMO);
                cam_.request_restart();
                last_change = Clock::now();
            }
        }
    }

    void deinit() {
        LOGI("shutting down");
        cam_.handler_shutdown();
        web_.reset();
        Logger::shutdown();
    }

    bool consume_restart() {
        bool r = restart_;
        restart_ = false;
        return r;
    }

    /* 参考原项目 cls_motapp::daemon() */
    void daemonize() {
        if (fork() > 0) {
            LOGI("going to daemon mode");
            exit(0);              /* 父进程退出，子进程被 init 收养、脱离终端 */
        }
        /* 不 chdir("/")：target_dir 是相对路径，需保留原工作目录 */
        setsid();
        int fd = open("/dev/null", O_RDWR);
        if (fd != -1) {
            dup2(fd, STDIN_FILENO);
            dup2(fd, STDOUT_FILENO);
            dup2(fd, STDERR_FILENO);
            close(fd);
        }
        signal(SIGTTOU, SIG_IGN);
        signal(SIGTTIN, SIG_IGN);
        signal(SIGTSTP, SIG_IGN);
    }

    void on_signal() {
        switch (g_motsignal) {
        case SIG_ALRM: cam_.snapshot_now(); break;     /* kill -ALRM  -> 抓拍 */
        case SIG_USR1: cam_.force_event_end(); break;  /* kill -USR1 -> 结束事件 */
        case SIG_HUP:  g_stop = 1; restart_ = true; break;  /* 重载（写死配置=重启） */
        case SIG_INT: case SIG_QUIT: case SIG_TERM: g_stop = 1; break;
        default: break;
        }
    }

private:
    cls_camera cam_;
    std::unique_ptr<cls_webu> web_;
    bool restart_ = false;
};

int main(int argc, char **argv) {
    (void)argc;
    (void)argv;

    setup_signals();

    cls_motapp app;
    g_app = &app;

    /* 外层循环支持 SIGHUP 重载（配置写死，重载即重新初始化） */
    do {
        if (!app.init()) {
            Logger::shutdown();
            return 1;
        }
        app.loop();
        app.deinit();
    } while (app.consume_restart());

    LOGI("Motion terminating");
    return 0;
}
