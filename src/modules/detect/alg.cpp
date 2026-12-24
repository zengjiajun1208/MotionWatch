#include "alg.hpp"

#include <algorithm>
#include <cstdlib>
#include <cstring>

#include "motion.hpp"

cls_alg::cls_alg(int w, int h)
    : w_(w), h_(h),
      threshold_maximum_(CFG_THRESHOLD_MAXIMUM > 0 ? CFG_THRESHOLD_MAXIMUM
                                                   : w * h * 3 / 2),
      ref_(static_cast<size_t>(w) * h, 0),
      ref_dyn_(static_cast<size_t>(w) * h, 0),
      motion_(static_cast<size_t>(w) * h, 0),
      tmp_(static_cast<size_t>(w) * h, 0),
      smartmask_(static_cast<size_t>(w) * h, 0),
      smartmask_buf_(static_cast<size_t>(w) * h, 0) {}

void cls_alg::reset(const uint8_t *y) {
    std::memcpy(ref_.data(), y, ref_.size());
    std::fill(ref_dyn_.begin(), ref_dyn_.end(), 0);
    std::fill(motion_.begin(), motion_.end(), 0);
    std::fill(smartmask_.begin(), smartmask_.end(), 0);
    std::fill(smartmask_buf_.begin(), smartmask_buf_.end(), 0);
    noise_ = CFG_NOISE_LEVEL;
    threshold_ = CFG_THRESHOLD;
    skip_frames_ = 0;
}

void cls_alg::morph(bool erode, bool cross) {
    static const int off9[9][2] = {{-1,-1},{0,-1},{1,-1},
                                   {-1, 0},{0, 0},{1, 0},
                                   {-1, 1},{0, 1},{1, 1}};
    static const int off5[5][2] = {{0,0},{-1,0},{1,0},{0,-1},{0,1}};
    const int (*off)[2] = cross ? off5 : off9;
    const int cnt = cross ? 5 : 9;
    const uint8_t border = erode ? 255 : 0;

    for (int y = 0; y < h_; ++y) {
        for (int x = 0; x < w_; ++x) {
            uint8_t val = erode ? 255 : 0;
            for (int k = 0; k < cnt; ++k) {
                int nx = x + off[k][0], ny = y + off[k][1];
                uint8_t v = (nx >= 0 && nx < w_ && ny >= 0 && ny < h_)
                                ? motion_[ny * w_ + nx] : border;
                val = erode ? std::min(val, v) : std::max(val, v);
            }
            tmp_[y * w_ + x] = val;
        }
    }
    motion_.swap(tmp_);
}

int cls_alg::largest_blob() {
    std::vector<uint8_t> seen(motion_.size(), 0);
    std::vector<int> stack;
    int largest = 0;
    const int n = w_ * h_;
    for (int i = 0; i < n; ++i) {
        if (!motion_[i] || seen[i]) continue;
        int area = 0;
        stack.push_back(i);
        seen[i] = 1;
        while (!stack.empty()) {
            int p = stack.back();
            stack.pop_back();
            ++area;
            int x = p % w_, y = p / w_;
            const int nb[4] = {x > 0 ? p - 1 : -1,
                               x + 1 < w_ ? p + 1 : -1,
                               y > 0 ? p - w_ : -1,
                               y + 1 < h_ ? p + w_ : -1};
            for (int q : nb) {
                if (q >= 0 && q < n && motion_[q] && !seen[q]) {
                    seen[q] = 1;
                    stack.push_back(q);
                }
            }
        }
        largest = std::max(largest, area);
    }
    return largest;
}

void cls_alg::despeckle(int &diffs) {
    for (const char *p = CFG_DESPECKLE_FILTER; *p; ++p) {
        switch (*p) {
        case 'E': morph(true, false); break;
        case 'e': morph(true, true);  break;
        case 'D': morph(false, false); break;
        case 'd': morph(false, true);  break;
        case 'l': {
            if (largest_blob() < CFG_MIN_BLOB_SIZE) {
                std::fill(motion_.begin(), motion_.end(), 0);
                diffs = 0;
                return;
            }
            break;
        }
        default: break;
        }
    }
    diffs = 0;
    for (uint8_t v : motion_) if (v) ++diffs;
}

int cls_alg::diff(const uint8_t *y) {
    const size_t n = ref_.size();
    int diffs = 0;
    for (size_t i = 0; i < n; ++i) {
        int d = std::abs(static_cast<int>(ref_[i]) - static_cast<int>(y[i]));
        motion_[i] = (d > noise_) ? 255 : 0;
        if (motion_[i]) ++diffs;
    }

    /* 整屏突变：开灯/遮挡，跳几帧并重建背景 */
#if CFG_LIGHTSWITCH_PERCENT > 0
    int limit = w_ * h_ * CFG_LIGHTSWITCH_PERCENT / 100;
    if (limit > 0 && diffs > limit) {
        LOGD("lightswitch: %d > %d, skip %d frames", diffs, limit,
             CFG_LIGHTSWITCH_FRAMES);
        skip_frames_ = CFG_LIGHTSWITCH_FRAMES;
        std::memcpy(ref_.data(), y, n);
        std::fill(ref_dyn_.begin(), ref_dyn_.end(), 0);
        std::fill(motion_.begin(), motion_.end(), 0);
        return 0;
    }
#endif

    if (diffs > threshold_maximum_) {
        std::memcpy(ref_.data(), y, n);
        std::fill(ref_dyn_.begin(), ref_dyn_.end(), 0);
        std::fill(motion_.begin(), motion_.end(), 0);
        return 0;
    }

    /* 智能掩码：用上一帧学到的长期运动区直接屏蔽，否则会被反复触发。
       必须在 despeckle 之前做，否则本帧 diffs 已经算完、清零无意义。 */
#if CFG_SMART_MASK_SPEED > 0
    for (size_t i = 0; i < motion_.size(); ++i) {
        if (smartmask_[i] > 20) motion_[i] = 0;
    }
#endif

    despeckle(diffs);
    return diffs;
}

void cls_alg::noise_tune(const uint8_t *y) {
#if CFG_NOISE_TUNE
    long sum = 0, count = 0;
    for (size_t i = 0; i < ref_.size(); ++i) {
        sum += std::abs(static_cast<int>(ref_[i]) - static_cast<int>(y[i])) + 1;
        ++count;
    }
    if (count > 3) sum /= count / 3;   /* 平均值放大 3 倍，防尖峰被稀释 */
    int next = 4 + (noise_ + static_cast<int>(sum)) / 2;
    noise_ = std::min(255, std::max(4, next));
#else
    (void)y;
#endif
}

void cls_alg::threshold_tune() {
#if CFG_THRESHOLD_TUNE
    /* 只降不升：静止期缓慢下调，事件期不动 */
    if (threshold_ > 1) --threshold_;
#else
    return;
#endif
}

void cls_alg::tune_smartmask() {
#if CFG_SMART_MASK_SPEED > 0
    /* 参数.txt 第 82-91 行的学习规则（简化版）：
       每帧运动像素短期积分 +5；结算周期 5*fps*(11-speed) 帧；
       长期记忆 >20 就把该像素从检测里屏蔽。 */
    const int speed = CFG_SMART_MASK_SPEED;
    const int period = 5 * CFG_FRAMERATE * (11 - speed);
    if (period <= 0) return;
    ++smartmask_frames_;
    for (size_t i = 0; i < motion_.size(); ++i) {
        if (motion_[i]) smartmask_buf_[i] += 5;
    }
    if (smartmask_frames_ < static_cast<uint32_t>(period)) return;
    smartmask_frames_ = 0;
    int div = CFG_FRAMERATE * (11 - speed);
    if (div <= 0) div = 1;
    for (size_t i = 0; i < motion_.size(); ++i) {
        int d = smartmask_buf_[i] / div;
        int val = static_cast<int>(smartmask_[i]) + d;
        smartmask_[i] = static_cast<uint8_t>(std::min(80, val));
        smartmask_buf_[i] %= static_cast<uint16_t>(div);
    }
    /* 注意：清零 motion_ 已移到 diff() 内（despeckle 之前）执行，
       这里只更新 smartmask_ 长期记忆，避免本帧 diffs 算完后清零无效。 */
#endif
}

void cls_alg::ref_frame_update(const uint8_t *y) {
    const size_t n = ref_.size();
    const int threshold_ref = std::max(1, noise_ * 20 / 100);
    const uint32_t accept_timer =
        static_cast<uint32_t>(CFG_STATIC_OBJECT_TIME * CFG_FRAMERATE);

    for (size_t i = 0; i < n; ++i) {
        int d = std::abs(static_cast<int>(ref_[i]) - static_cast<int>(y[i]));
        if (d > threshold_ref) {
            if (ref_dyn_[i] == 0) {
                ref_dyn_[i] = 1;                 /* 第一次出现，给观察期 */
            } else if (ref_dyn_[i] > accept_timer) {
                ref_dyn_[i] = 0;                 /* 停够久，承认是背景 */
                ref_[i] = y[i];
            } else if (motion_[i] != 0) {
                ++ref_dyn_[i];                   /* 仍是运动像素，排除在背景外 */
            } else {
                ref_dyn_[i] = 0;                /* 半速融合 */
                ref_[i] = static_cast<uint8_t>(
                    (static_cast<int>(ref_[i]) + y[i]) / 2);
            }
        } else {
            ref_dyn_[i] = 0;                    /* 缓慢光照漂移直接跟随 */
            ref_[i] = y[i];
        }
    }
}
