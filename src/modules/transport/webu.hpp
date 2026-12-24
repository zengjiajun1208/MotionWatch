/*
 * webu.hpp —— HTTP 浏览（参考原项目 webu.cpp / webu_ans.cpp /
 *            webu_stream.cpp / webu_getimg.cpp）
 * 保留：MHD 服务、URL 路由、multipart MJPEG、按需压帧、网页动作开关。
 * 配置写死，所以没有 webu_post 的改配置写回，也没有 json/状态接口。
 */
#pragma once

#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

#include "motion.hpp"

class cls_camera;

/* 最新帧交接：camera 线程 publish，每个浏览器连接一条 MHD 线程取 */
struct FrameHub {
    std::mutex mu;
    std::condition_variable cv;
    std::vector<uint8_t> jpeg;
    uint64_t seq = 0;
    int clients = 0;
    bool stop = false;

    int clients_now();
    void publish(const std::vector<uint8_t> &frame);
    void wake_all();
};

extern FrameHub g_hub;

class cls_webu {
public:
    explicit cls_webu(cls_camera *cam);
    ~cls_webu();

    bool startup();
    void shutdown();

    cls_camera *camera() const { return cam_; }

private:
    struct Impl;
    std::unique_ptr<Impl> p_;
    cls_camera *cam_;
};
