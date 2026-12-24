/*
 * video_v4l2.hpp —— V4L2 本地摄像头采集（参考原项目 video_v4l2.cpp）
 * 保留 xioctl 的 EINTR 重试、mmap 四缓冲、QBUF/DQBUF 成对、poll 超时看门狗、
 * 断连退避重连；只支持本地 V4L2，没有 netcam / libcam。
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>

class cls_v4l2cam {
public:
    cls_v4l2cam();
    ~cls_v4l2cam();

    bool open();
    void close();
    /* 取一帧到 YUV420P 缓冲，失败返回 false（上层累计重连） */
    bool next(uint8_t *yuv);

    int width() const;
    int height() const;
    size_t frame_size() const;

private:
    struct Impl;
    std::unique_ptr<Impl> p_;
};
