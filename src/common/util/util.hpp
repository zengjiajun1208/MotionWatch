#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "motion.hpp"

/* 工具函数：原项目 util.cpp 里保留下来的必要部分 */
std::string util_strftime(const char *fmt, const struct timespec *ts);
bool util_mkdir_p(const std::string &path);
void util_exec_command(const char *cmd, const char *arg);
uint8_t util_clamp(int v);
std::string util_event_name(const char *prefix, const char *ext,
                            int event_no, int seq);
