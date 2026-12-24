/*
 * movie.hpp —— 录像（参考原项目 movie.cpp）
 * FFmpeg 标准流程：建管道 -> 逐帧 send_frame/receive_packet -> flush 排空 -> 写文件尾。
 */
#pragma once

#include <cstdint>
#include <memory>
#include <string>

#include "motion.hpp"

class cls_movie {
public:
    cls_movie();
    ~cls_movie();

    bool start(const std::string &path, int w, int h, int fps);
    bool write(const uint8_t *yuv);
    void stop();
    bool running() const;

private:
    struct Impl;
    std::unique_ptr<Impl> p_;
};
