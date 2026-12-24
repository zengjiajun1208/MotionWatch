/*
 * schedule.hpp —— 定时任务（参考原项目 schedule.cpp / camera.cpp::init_schedule）
 * 不解析 schedule_params 字符串，时段表直接来自 config.h 的 CFG_SCHEDULE_TABLE。
 */
#pragma once

#include "motion.hpp"

class cls_schedule {
public:
    /* 按当前星期/时分判断该不该检测；CFG_PAUSE=schedule 时生效 */
    bool detection_enabled();
    /* 每帧调用，刷新暂停状态 */
    void check(bool &pause);
    bool paused() const { return paused_; }

private:
    bool paused_ = false;
};
