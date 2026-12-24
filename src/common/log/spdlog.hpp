/*
 * spdlog.hpp —— 全项目唯一的日志实现（原项目 src/spdlog.hpp，修正了 include）
 * 原项目里 spdlog.cpp 引用的 "Logger.h" 不存在，且没进 Makefile.am，
 * 所以这套日志从未参与构建；这里让它成为唯一日志。
 */
#pragma once

/* Debian 系 libspdlog-dev 默认是动态库，使用 spdlog 头文件时必须声明
   header-only，否则链接期会报未定义符号（stdout_color_sink 等）。 */
#ifndef SPDLOG_HEADER_ONLY
#define SPDLOG_HEADER_ONLY
#endif

#include <memory>
#include <string>
#include <spdlog/spdlog.h>

#include "config.h"

class Logger {
public:
    static bool init(const std::string &filename);
    static std::shared_ptr<spdlog::logger> getLogger();
    static void shutdown();
};

/* printf 风格接口：各模块用 LOGI("...%d", x)，内部转成 spdlog 的 {} 格式 */
#include <cstdarg>
#include <cstdio>

namespace motion_log {

inline spdlog::level::level_enum to_level(int level) {
    switch (level) {
        case 1: return spdlog::level::err;
        case 2: return spdlog::level::warn;
        case 3: return spdlog::level::info;
        default: return spdlog::level::debug;
    }
}

inline void write(int level, const char *fmt, ...) {
    if (level > CFG_LOG_LEVEL) return;
    char buf[2048];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    auto lg = Logger::getLogger();
    if (lg) lg->log(to_level(level), "{}", buf);
}

} // namespace motion_log

#define LOGE(...) ::motion_log::write(1, __VA_ARGS__)
#define LOGW(...) ::motion_log::write(2, __VA_ARGS__)
#define LOGI(...) ::motion_log::write(3, __VA_ARGS__)
#define LOGD(...) ::motion_log::write(4, __VA_ARGS__)
