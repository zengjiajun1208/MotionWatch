#include "picture.hpp"

#include <cstdio>
#include <cstdlib>
#include <vector>

extern "C" {
#include <jpeglib.h>
}

#include "config.h"
#include "motion.hpp"
#include "util.hpp"
#include "video_convert.hpp"

bool cls_picture::encode(const uint8_t *yuv, int quality,
                         std::vector<uint8_t> &jpeg) {
    std::vector<uint8_t> rgb;
    conv_yuv420p_to_rgb(yuv, w_, h_, rgb);

    struct jpeg_compress_struct cinfo;
    struct jpeg_error_mgr jerr;
    cinfo.err = jpeg_std_error(&jerr);
    jpeg_create_compress(&cinfo);

    unsigned char *buf = nullptr;
    unsigned long len = 0;
    jpeg_mem_dest(&cinfo, &buf, &len);
    cinfo.image_width = static_cast<JDIMENSION>(w_);
    cinfo.image_height = static_cast<JDIMENSION>(h_);
    cinfo.input_components = 3;
    cinfo.in_color_space = JCS_RGB;
    jpeg_set_defaults(&cinfo);
    jpeg_set_quality(&cinfo, quality, TRUE);
    jpeg_start_compress(&cinfo, TRUE);
    while (cinfo.next_scanline < cinfo.image_height) {
        JSAMPROW row = rgb.data() +
                       static_cast<size_t>(cinfo.next_scanline) * w_ * 3;
        jpeg_write_scanlines(&cinfo, &row, 1);
    }
    jpeg_finish_compress(&cinfo);
    jpeg_destroy_compress(&cinfo);

    if (!buf || len == 0) {
        if (buf) std::free(buf);
        return false;
    }
    jpeg.assign(buf, buf + len);
    std::free(buf);
    return true;
}

bool cls_picture::save(const uint8_t *yuv, const std::string &path) {
    std::vector<uint8_t> jpeg;
    if (!encode(yuv, CFG_PICTURE_QUALITY, jpeg)) return false;
    return save_jpeg(jpeg, path);
}

bool cls_picture::save_jpeg(const std::vector<uint8_t> &jpeg,
                            const std::string &path) {
    if (jpeg.empty()) return false;
    FILE *fp = std::fopen(path.c_str(), "wb");
    if (!fp) {
        LOGE("cannot write %s", path.c_str());
        return false;
    }
    size_t n = std::fwrite(jpeg.data(), 1, jpeg.size(), fp);
    std::fclose(fp);
    if (n != jpeg.size()) {
        LOGE("short write on %s", path.c_str());
        return false;
    }
    LOGI("picture saved: %s (%zu bytes)", path.c_str(), jpeg.size());
    return true;
}
