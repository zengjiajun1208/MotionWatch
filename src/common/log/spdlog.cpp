/*
 * spdlog.cpp —— 唯一日志实现（参考原项目 src/spdlog.cpp）
 * 控制台 + 滚动文件双 sink，flush 策略保留。
 */
#include "spdlog.hpp"

#include <spdlog/sinks/stdout_color_sinks.h>
#include <spdlog/sinks/rotating_file_sink.h>

#include <mutex>
#include <vector>

namespace {
std::shared_ptr<spdlog::logger> g_logger;
std::mutex g_mutex;
}

bool Logger::init(const std::string &filename) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_logger) return true;

    auto console_sink = std::make_shared<spdlog::sinks::stdout_color_sink_mt>();
    auto file_sink = std::make_shared<spdlog::sinks::rotating_file_sink_mt>(
        filename, 10 * 1024 * 1024, 3);
    std::vector<spdlog::sink_ptr> sinks = {console_sink, file_sink};

    auto logger = std::make_shared<spdlog::logger>(
        "motion", sinks.begin(), sinks.end());
    logger->set_level(spdlog::level::debug);
    logger->set_pattern("[%Y-%m-%d %H:%M:%S.%e] [%l] [TID:%t] [%s:%#] %v");
    logger->flush_on(spdlog::level::warn);

    g_logger = logger;
    return true;
}

std::shared_ptr<spdlog::logger> Logger::getLogger() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_logger;
}

void Logger::shutdown() {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_logger) {
        g_logger->flush();
        g_logger.reset();
    }
}
