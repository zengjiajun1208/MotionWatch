/*
 * picture.hpp —— 图片存储（参考原项目 picture.cpp / jpegutils.cpp）
 * libjpeg 内存压缩，YUV420P -> RGB24 -> JPEG，存图与 MJPEG 推流共用编码。
 */
#pragma once

#include <cstdint>
#include <string>
#include <vector>

class cls_picture {
public:
    cls_picture(int w, int h) : w_(w), h_(h) {}

    bool encode(const uint8_t *yuv, int quality, std::vector<uint8_t> &jpeg);
    bool save(const uint8_t *yuv, const std::string &path);
    bool save_jpeg(const std::vector<uint8_t> &jpeg, const std::string &path);

private:
    int w_, h_;
};
