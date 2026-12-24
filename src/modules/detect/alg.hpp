/*
 * alg.hpp —— 帧差检测（参考原项目 alg.cpp）
 * 保留：diff 帧差、EedDl 去噪+连通域、noise_tune、threshold_tune、
 *      tune_smartmask、ref_frame_update 的 ref_dyn 观察期、lightswitch 整屏突变。
 * 没有 alg_sec 次级检测、没有目标定位。
 */
#pragma once

#include <cstdint>
#include <vector>

#include "config.h"

class cls_alg {
public:
    cls_alg(int w, int h);

    void reset(const uint8_t *y);                 /* 首帧建背景 */
    int diff(const uint8_t *y);                   /* 帧差 -> 去噪后 diffs */
    void noise_tune(const uint8_t *y);
    void threshold_tune();
    void tune_smartmask();
    void ref_frame_update(const uint8_t *y);

    int noise() const { return noise_; }
    int threshold() const { return threshold_; }
    int threshold_maximum() const { return threshold_maximum_; }
    int skip_frames() const { return skip_frames_; }
    void clear_skip() { skip_frames_ = 0; }
    const uint8_t *motion_map() const { return motion_.data(); }

private:
    void despeckle(int &diffs);
    void morph(bool erode, bool cross);
    int largest_blob();

    int w_, h_;
    int noise_ = CFG_NOISE_LEVEL;
    int threshold_ = CFG_THRESHOLD;
    int threshold_maximum_;
    int skip_frames_ = 0;
    int smartmask_settle_ = 0;
    uint32_t smartmask_frames_ = 0;

    std::vector<uint8_t> ref_;        /* 参考帧 Y 平面 */
    std::vector<uint16_t> ref_dyn_;   /* 变化持续帧数 */
    std::vector<uint8_t> motion_;     /* 运动图 0/255 */
    std::vector<uint8_t> tmp_;
    std::vector<uint8_t> smartmask_;  /* 长期记忆 */
    std::vector<uint16_t> smartmask_buf_;
};
