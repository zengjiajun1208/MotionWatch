#include "camera.hpp"

#include <algorithm>
#include <cstring>

#include "alg.hpp"
#include "config.h"
#include "movie.hpp"
#include "picture.hpp"
#include "schedule.hpp"
#include "util.hpp"
#include "video_v4l2.hpp"
#include "webu.hpp"

using Clock = std::chrono::steady_clock;

cls_camera::cls_camera() = default;
cls_camera::~cls_camera() { handler_shutdown(); cleanup(); }

bool cls_camera::init() {
    /* 支持 SIGHUP 重启：init 必须幂等，先清掉上一次的事件/暂停状态 */
    in_event_ = false;
    ending_ = false;
    pause_ = false;
    manual_pause_.store(false);
    detecting_motion_ = false;
    motion_streak_ = 0;
    postcap_ = 0;
    event_no_ = 0;
    file_seq_ = 0;
    pic_countdown_ = 0;
    frame_index_ = 0;
    fail_cnt_ = 0;
    frame_skip_ = 0;
    last_sec_ = -1;
    want_snapshot_.store(false);
    want_event_.store(false);
    want_event_end_.store(false);
    want_restart_.store(false);

    v4l2cam_.reset(new cls_v4l2cam());
    if (!v4l2cam_->open()) {
        LOGE("cannot open V4L2 camera");
        return false;
    }
    w_ = v4l2cam_->width();
    h_ = v4l2cam_->height();
    fsz_ = v4l2cam_->frame_size();
    if (w_ <= 0 || h_ <= 0 || fsz_ == 0) return false;

    cur_.assign(fsz_, 128);
    image_.yuv.assign(fsz_, 128);
    slots_.assign(CFG_RING_SIZE, ctx_ring_slot());
    for (auto &s : slots_) s.yuv.assign(fsz_, 128);

    /* 首帧建背景（原项目 init_firstimage + init_ref） */
    if (!v4l2cam_->next(cur_.data())) {
        LOGE("cannot get first image");
        return false;
    }
    alg_.reset(new cls_alg(w_, h_));
    alg_->reset(cur_.data());
    picture_.reset(new cls_picture(w_, h_));
    movie_.reset(new cls_movie());
    schedule_.reset(new cls_schedule());

    last_motion_ = movie_start_ = last_pub_ = t_start_ = Clock::now();
    LOGI("camera init done: %dx%d @ %d fps, threshold=%d noise=%d ring=%d",
         w_, h_, CFG_FRAMERATE, CFG_THRESHOLD, CFG_NOISE_LEVEL, CFG_RING_SIZE);
    return true;
}

void cls_camera::cleanup() {
    if (movie_) movie_->stop();
    movie_.reset();
    picture_.reset();
    alg_.reset();
    schedule_.reset();
    v4l2cam_.reset();
}

void cls_camera::handler_startup() {
    if (handler_running_.load()) return;
    handler_stop_.store(false);
    handler_running_.store(true);
    thread_ = std::thread([this] { handler(); });
}

void cls_camera::handler_shutdown() {
    handler_stop_.store(true);
    if (thread_.joinable()) thread_.join();
    handler_running_.store(false);
}

void cls_camera::snapshot_now() { want_snapshot_.store(true); }
void cls_camera::trigger_event() { want_event_.store(true); }
void cls_camera::force_event_end() { want_event_end_.store(true); }
void cls_camera::request_restart() { want_restart_.store(true); }
void cls_camera::toggle_pause() {
    bool v = manual_pause_.load();
    manual_pause_.store(!v);
    LOGI("manual pause %s", (!v) ? "on" : "off");
}

void cls_camera::prepare() {
    ++frame_index_;
    frame_no_.store(frame_index_);
}

void cls_camera::resetimages() {
    image_.diffs = 0;
    image_.diffs_raw = 0;
    image_.motion = false;
    image_.trigger = false;
    image_.precap = false;
    image_.postcap = false;
    image_.save_pic = false;
    image_.save_movie = false;
    clock_gettime(CLOCK_REALTIME, &image_.imgts);
}

void cls_camera::capture() {
    if (!v4l2cam_->next(cur_.data())) {
        ++fail_cnt_;
        image_.diffs = 0;
        if (fail_cnt_ >= CFG_DEVICE_TMO * CFG_FRAMERATE) {
            LOGW("camera lost, reconnecting...");
            if (movie_) movie_->stop();
            in_event_ = ending_ = false;
            v4l2cam_->close();
            std::this_thread::sleep_for(
                std::chrono::seconds(CFG_RECONNECT_SLEEP_SEC));
            if (v4l2cam_->open() && v4l2cam_->next(cur_.data())) {
                alg_->reset(cur_.data());
                fail_cnt_ = 0;
                LOGI("camera recovered, reference rebuilt");
            } else {
                fail_cnt_ = CFG_DEVICE_TMO * CFG_FRAMERATE;
            }
        }
        std::memcpy(image_.yuv.data(), cur_.data(), fsz_);
        return;
    }
    fail_cnt_ = 0;
    std::memcpy(image_.yuv.data(), cur_.data(), fsz_);
}

void cls_camera::detection() {
    if (frame_skip_ > 0) {
        --frame_skip_;
        image_.diffs = 0;
        return;
    }
    if (pause_) {
        image_.diffs = 0;
        return;
    }
    image_.diffs = alg_->diff(cur_.data());
    image_.diffs_raw = image_.diffs;
    if (alg_->skip_frames() > 0) {
        frame_skip_ = alg_->skip_frames();
        alg_->clear_skip();
    }
}

void cls_camera::tuning() {
    if (pause_) return;
    time_t sec = std::time(nullptr);
    if (CFG_NOISE_TUNE && sec != last_sec_ && !detecting_motion_ &&
        image_.diffs <= alg_->threshold()) {
        alg_->noise_tune(cur_.data());
    }
    last_sec_ = static_cast<int>(sec);
    if (CFG_THRESHOLD_TUNE && !detecting_motion_) alg_->threshold_tune();
    if (CFG_SMART_MASK_SPEED > 0 && !detecting_motion_) alg_->tune_smartmask();
    /* 先帧差、后背景更新：顺序反了等于当前帧减自己 */
    alg_->ref_frame_update(cur_.data());
}

void cls_camera::ring_process() {
    /* 环形缓冲入队：事件开场时从这里回溯 pre_capture 帧 */
    int idx = ring_in_;
    std::memcpy(slots_[idx].yuv.data(), cur_.data(), fsz_);
    slots_[idx].ts = image_.imgts;
    slots_[idx].motion = image_.motion;
    slots_[idx].diffs = image_.diffs;
    ring_in_ = (ring_in_ + 1) % CFG_RING_SIZE;
}

void cls_camera::start_event() {
    ++event_no_;
    in_event_ = true;
    detecting_motion_ = true;
    pic_countdown_ = 0;
    movie_start_ = Clock::now();
    movie_->start(util_event_name("movie", "." CFG_MOVIE_CONTAINER,
                                 event_no_, ++file_seq_),
                  w_, h_, CFG_FRAMERATE);

    /* 预录：从环形缓冲按时间正序补写事件前的帧（最旧先写，避免录像开头倒放） */
    int idx = (ring_in_ - 1 + CFG_RING_SIZE) % CFG_RING_SIZE;
    for (int k = CFG_PRE_CAPTURE; k >= 1; --k) {
        int p = (idx - k + CFG_RING_SIZE * 2) % CFG_RING_SIZE;
        if (movie_->running()) movie_->write(slots_[p].yuv.data());
    }

    LOGI("event %d START, diffs=%d noise=%d", event_no_, image_.diffs,
         alg_->noise());
    if (std::strcmp(CFG_PICTURE_OUTPUT, "off") != 0) {
        picture_->save(cur_.data(), util_event_name("pic", ".jpg",
                                                   event_no_, ++file_seq_));
    }
    util_exec_command(CFG_ON_EVENT_START, nullptr);
    util_exec_command(CFG_ON_MOVIE_START, nullptr);
}

void cls_camera::slice_movie() {
    movie_->stop();
    movie_->start(util_event_name("movie", "." CFG_MOVIE_CONTAINER,
                                 event_no_, ++file_seq_),
                  w_, h_, CFG_FRAMERATE);
    movie_start_ = Clock::now();
    LOGI("event %d movie sliced", event_no_);
}

void cls_camera::actions_motion() {
    /* 防抖：连续 N 帧运动才触发 */
    if (image_.diffs > alg_->threshold() &&
        image_.diffs < alg_->threshold_maximum()) {
        image_.motion = true;
        ++motion_streak_;
        detecting_motion_ = true;
        last_motion_ = Clock::now();
    } else {
        motion_streak_ = 0;
    }

    if (!in_event_ && !ending_ && motion_streak_ >= CFG_MINIMUM_MOTION_FRAMES) {
        start_event();
    }
}

void cls_camera::actions_event() {
    if ((in_event_ || ending_) && movie_->running()) {
        movie_->write(cur_.data());
        if (CFG_MOVIE_MAX_TIME > 0 &&
            Clock::now() - movie_start_ >=
                std::chrono::seconds(CFG_MOVIE_MAX_TIME)) {
            slice_movie();
        }
    }

    if (in_event_ && !image_.motion &&
        Clock::now() - last_motion_ >=
            std::chrono::seconds(CFG_EVENT_GAP)) {
        in_event_ = false;
        ending_ = true;
        postcap_ = CFG_POST_CAPTURE;
        LOGI("event %d gap reached, post-capture %d frames",
             event_no_, postcap_);
    }
    if (ending_ && --postcap_ <= 0) {
        movie_->stop();
        ending_ = false;
        detecting_motion_ = false;
        LOGI("event %d END", event_no_);
        util_exec_command(CFG_ON_EVENT_END, nullptr);
        util_exec_command(CFG_ON_MOVIE_END, nullptr);
    }
}

void cls_camera::actions() {
    /* 网页/信号强制触发：直接开事件，不依赖本帧 diffs（否则会被防抖 streak 清零吞掉） */
    if (want_event_.exchange(false) && !in_event_ && !ending_) {
        image_.motion = true;
        detecting_motion_ = true;
        last_motion_ = Clock::now();
        start_event();
    }
    /* kill -USR1：强制结束当前运动事件（停止录像、进入补录） */
    if (want_event_end_.exchange(false) && (in_event_ || ending_)) {
        in_event_ = false;
        ending_ = true;
        postcap_ = CFG_POST_CAPTURE;
        LOGI("event %d forced end (USR1)", event_no_);
        util_exec_command(CFG_ON_EVENT_END, nullptr);
    }
    actions_motion();

    if ((in_event_ || ending_) &&
        std::strcmp(CFG_PICTURE_OUTPUT, "off") != 0) {
        if (pic_countdown_ <= 0) {
            picture_->save(cur_.data(), util_event_name("pic", ".jpg",
                                                       event_no_, ++file_seq_));
            pic_countdown_ = CFG_FRAMERATE;
        } else {
            --pic_countdown_;
        }
    }
    actions_event();
}

void cls_camera::snapshot() {
    if (!want_snapshot_.exchange(false)) return;
    picture_->save(cur_.data(), util_event_name("snapshot", ".jpg", 0,
                                               ++file_seq_));
}

void cls_camera::timelapse() {
#if CFG_TIMELAPSE_INTERVAL > 0
    if (frame_index_ % CFG_TIMELAPSE_INTERVAL == 0 && !movie_->running()) {
        movie_->start(util_event_name("timelapse", "." CFG_MOVIE_CONTAINER,
                                     0, ++file_seq_),
                      w_, h_, CFG_FRAMERATE);
    }
    if (movie_->running()) movie_->write(cur_.data());
    if (frame_index_ % (CFG_TIMELAPSE_INTERVAL * 100) == 0) movie_->stop();
#endif
}

void cls_camera::webu_frame() {
    int clients = g_hub.clients_now();
    auto now = Clock::now();
    auto period = std::chrono::microseconds(1000000 / CFG_WEB_STREAM_FPS);
#if CFG_STREAM_MOTION
    if (!detecting_motion_) {
        period = std::chrono::microseconds(1000000 / CFG_STREAM_MOTION_FPS);
    }
#endif
    if (clients > 0 && now - last_pub_ >= period) {
        std::vector<uint8_t> jpeg;
        if (picture_->encode(cur_.data(), CFG_WEB_QUALITY, jpeg)) {
            g_hub.publish(jpeg);
            last_pub_ = now;
        }
    }
}

void cls_camera::check_schedule() {
    bool sched_pause = false;
    schedule_->check(sched_pause);
    pause_ = sched_pause || manual_pause_.load();
}

void cls_camera::frametiming() {
    auto period = std::chrono::microseconds(1000000 / CFG_FRAMERATE);
    std::this_thread::sleep_until(
        t_start_ + period * static_cast<int64_t>(frame_index_));
}

void cls_camera::reconnect() {
    if (!want_restart_.exchange(false)) return;
    LOGI("restart requested");
    if (movie_) movie_->stop();
    in_event_ = ending_ = false;
    v4l2cam_->close();
    if (v4l2cam_->open() && v4l2cam_->next(cur_.data())) {
        alg_->reset(cur_.data());
    }
}

void cls_camera::handler() {
    LOGI("camera handler started");
    while (!handler_stop_.load()) {
        if (want_restart_.load()) reconnect();
        prepare();
        resetimages();
        capture();
        ring_process();
        detection();
        tuning();
        actions();
        snapshot();
        timelapse();
        webu_frame();
        check_schedule();
        frametiming();
    }
    cleanup();
    LOGI("camera handler stopped");
    handler_running_.store(false);
}
