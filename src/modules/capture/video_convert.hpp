/*
 * video_convert.hpp —— 像素格式转 YUV420P（参考原项目 video_convert.cpp）
 * 全项目统一 YUV420P：检测只吃 Y 平面、FFmpeg 可直接编码。
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

/* fourcc: 0x56595559='YUYV' 等，用宏在 video_v4l2.cpp 里判断 */
bool conv_yuyv_to_yuv420p(uint8_t *dst, const uint8_t *src, int w, int h);
bool conv_mjpg_to_yuv420p(uint8_t *dst, const uint8_t *src, size_t len,
                          int w, int h);
bool conv_yu12_copy(uint8_t *dst, const uint8_t *src, size_t len, size_t fsz);
uint8_t *conv_yuv420p_to_rgb(const uint8_t *yuv, int w, int h,
                             std::vector<uint8_t> &rgb);
