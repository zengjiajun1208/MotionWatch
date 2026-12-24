#include "schedule.hpp"

#include <cstring>

#include "util.hpp"

struct sched_rule {
    int enabled;
    int st_hr, st_min, en_hr, en_min;
};

/* 直接来自 config.h 的常量表，没有任何字符串解析 */
static const sched_rule k_rules[7] = CFG_SCHEDULE_TABLE;

bool cls_schedule::detection_enabled() {
    if (std::strcmp(CFG_PAUSE, "on") == 0) return false;
    if (std::strcmp(CFG_PAUSE, "off") == 0) return true;

    time_t t = std::time(nullptr);
    struct tm lt;
#ifdef _WIN32
    struct tm *p = std::localtime(&t);
    if (p) lt = *p;
    else std::memset(&lt, 0, sizeof(lt));
#else
    localtime_r(&t, &lt);
#endif
    const sched_rule &r = k_rules[lt.tm_wday];
    if (!r.enabled) return false;
    int cur = lt.tm_hour * 60 + lt.tm_min;
    int start = r.st_hr * 60 + r.st_min;
    int end = r.en_hr * 60 + r.en_min;
    return (cur >= start) && (cur <= end);
}

void cls_schedule::check(bool &pause) {
    bool enabled = detection_enabled();
    bool want_pause = !enabled;
    if (want_pause != paused_) {
        paused_ = want_pause;
        LOGI("schedule: detection %s", paused_ ? "paused" : "resumed");
    }
    pause = paused_;
}
