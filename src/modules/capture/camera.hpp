/*
 * camera.hpp —— Capture 主循环（参考原项目 camera.cpp::handler）
 * 每帧顺序与原项目一致，只摘掉 overlay()（draw 已删）和 check_config()（配置写死）：
 *   init -> prepare -> resetimages -> capture -> detection -> tuning
 *        -> actions -> snapshot -> timelapse -> webu_frame
 *        -> check_schedule -> frametiming
 */
#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <thread>
#include <vector>

#include "motion.hpp"

class cls_v4l2cam;
class cls_alg;
class cls_picture;
class cls_movie;
class cls_schedule;
class cls_webu;

class cls_camera {
public:
    cls_camera();
    ~cls_camera();

    bool init();
    void cleanup();
    void handler();
    void handler_startup();
    void handler_shutdown();

    uint64_t frame_count() const { return frame_no_.load(); }
    bool running() const { return handler_running_.load(); }

    /* 网页动作（从 MHD 线程调用，全部用原子量交接） */
    void snapshot_now();
    void toggle_pause();
    void request_restart();
    void trigger_event();
    void force_event_end();

private:
    void prepare();
    void resetimages();
    void capture();
    void detection();
    void tuning();
    void actions();
    void actions_motion();
    void actions_event();
    void snapshot();
    void timelapse();
    void webu_frame();
    void check_schedule();
    void frametiming();
    void ring_process();
    void reconnect();
    void start_event();
    void slice_movie();

    std::unique_ptr<cls_v4l2cam> v4l2cam_;
    std::unique_ptr<cls_alg> alg_;
    std::unique_ptr<cls_picture> picture_;
    std::unique_ptr<cls_movie> movie_;
    std::unique_ptr<cls_schedule> schedule_;

    int w_ = 0, h_ = 0;
    size_t fsz_ = 0;
    std::vector<uint8_t> cur_;
    ctx_image_data image_;

    /* 环形缓冲：只为事件开场回溯 pre_capture 帧服务 */
    std::vector<ctx_ring_slot> slots_;
    int ring_in_ = 0;

    /* 事件状态机 */
    bool in_event_ = false;
    bool ending_ = false;
    bool pause_ = false;
    bool detecting_motion_ = false;
    int motion_streak_ = 0;
    int postcap_ = 0;
    int event_no_ = 0;
    int file_seq_ = 0;
    int pic_countdown_ = 0;
    int last_diffs_ = 0;
    int fail_cnt_ = 0;
    int frame_skip_ = 0;
    int last_sec_ = -1;
    std::chrono::steady_clock::time_point last_motion_;
    std::chrono::steady_clock::time_point movie_start_;
    std::chrono::steady_clock::time_point last_pub_;
    std::chrono::steady_clock::time_point t_start_;
    uint64_t frame_index_ = 0;

    std::atomic<uint64_t> frame_no_{0};
    std::atomic<bool> handler_stop_{true};
    std::atomic<bool> handler_running_{false};
    std::atomic<bool> want_snapshot_{false};
    std::atomic<bool> want_event_{false};
    std::atomic<bool> want_event_end_{false};
    std::atomic<bool> want_restart_{false};
    std::atomic<bool> manual_pause_{false};
    std::thread thread_;
};
