/*
 * motion.hpp —— 全局结构（参考原项目 motion.hpp，去掉已删模块的前向声明）
 * 没有 cls_config、没有 cls_dbse / cls_draw / cls_sound / cls_algsec /
 * cls_netcam / cls_video_loopback 的任何声明。
 */
#pragma once

#include <cstdint>
#include <ctime>
#include <string>
#include <vector>

#include "config.h"
#include "spdlog.hpp"

#define CAPTURE_SUCCESS 0
#define CAPTURE_FAILURE 1

class cls_motapp;
class cls_camera;
class cls_webu;
class cls_alg;
class cls_v4l2cam;
class cls_picture;
class cls_movie;
class cls_schedule;

extern cls_motapp *g_app;

/* 一帧 YUV420P 图像及其在事件流水线里的标记（对照原项目 ctx_image_data） */
struct ctx_image_data {
    std::vector<uint8_t> yuv;
    struct timespec imgts {};
    int diffs = 0;
    int diffs_raw = 0;
    bool motion = false;
    bool trigger = false;
    bool precap = false;
    bool postcap = false;
    bool save_pic = false;
    bool save_movie = false;
};

/* 环形缓冲槽 */
struct ctx_ring_slot {
    std::vector<uint8_t> yuv;
    struct timespec ts {};
    bool motion = false;
    int diffs = 0;
};
