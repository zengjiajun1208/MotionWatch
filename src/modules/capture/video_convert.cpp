#include "video_convert.hpp"

#include <cstring>
#include <vector>

extern "C" {
#include <jpeglib.h>
}

#include "util.hpp"

bool conv_yuyv_to_yuv420p(uint8_t *dst, const uint8_t *src, int w, int h) {
    uint8_t *dy = dst;
    const uint8_t *s = src;
    for (int i = w * h; i > 0; --i) {
        *dy++ = *s;
        s += 2;
    }
    uint8_t *du = dst + w * h;
    uint8_t *dv = du + (w * h) / 4;
    const uint8_t *su = src + 1;
    const uint8_t *su2 = src + w * 2 + 1;
    for (int i = h / 2; i > 0; --i) {
        for (int j = w / 2; j > 0; --j) {
            *du++ = static_cast<uint8_t>((static_cast<int>(*su) + *su2) / 2);
            su += 2; su2 += 2;
            *dv++ = static_cast<uint8_t>((static_cast<int>(*su) + *su2) / 2);
            su += 2; su2 += 2;
        }
        su += w * 2;
        su2 += w * 2;
    }
    return true;
}

bool conv_mjpg_to_yuv420p(uint8_t *dst, const uint8_t *src, size_t len,
                          int w, int h) {
    struct jpeg_decompress_struct cinfo;
    struct jpeg_error_mgr jerr;
    cinfo.err = jpeg_std_error(&jerr);
    jpeg_create_decompress(&cinfo);
    jpeg_mem_src(&cinfo, const_cast<unsigned char *>(src),
                 static_cast<unsigned long>(len));
    if (jpeg_read_header(&cinfo, TRUE) != JPEG_HEADER_OK) {
        jpeg_destroy_decompress(&cinfo);
        return false;
    }
    cinfo.out_color_space = JCS_RGB;
    jpeg_start_decompress(&cinfo);
    int sw = static_cast<int>(cinfo.output_width);
    int sh = static_cast<int>(cinfo.output_height);
    std::vector<uint8_t> rgb(static_cast<size_t>(sw) * sh * 3, 0);
    while (cinfo.output_scanline < cinfo.output_height) {
        JSAMPROW row = rgb.data() +
                       static_cast<size_t>(cinfo.output_scanline) * sw * 3;
        jpeg_read_scanlines(&cinfo, &row, 1);
    }
    jpeg_finish_decompress(&cinfo);
    jpeg_destroy_decompress(&cinfo);
    if (sw <= 0 || sh <= 0) return false;

    uint8_t *dy = dst;
    uint8_t *du = dst + w * h;
    uint8_t *dv = du + (w * h) / 4;
    for (int y = 0; y < h; ++y) {
        int sy = y * sh / h;
        for (int x = 0; x < w; ++x) {
            int sx = x * sw / w;
            const uint8_t *p = rgb.data() + (static_cast<size_t>(sy) * sw + sx) * 3;
            int r = p[0], g = p[1], b = p[2];
            *dy++ = util_clamp(((66 * r + 129 * g + 25 * b + 128) >> 8) + 16);
            if ((y % 2 == 0) && (x % 2 == 0)) {
                *du++ = util_clamp(((-38 * r - 74 * g + 112 * b + 128) >> 8) + 128);
                *dv++ = util_clamp(((112 * r - 94 * g - 18 * b + 128) >> 8) + 128);
            }
        }
    }
    return true;
}

bool conv_yu12_copy(uint8_t *dst, const uint8_t *src, size_t len, size_t fsz) {
    size_t n = len < fsz ? len : fsz;
    std::memcpy(dst, src, n);
    if (n < fsz) std::memset(dst + n, 128, fsz - n);
    return true;
}

/* YUV420P -> RGB24，供 JPEG 压缩用 */
uint8_t *conv_yuv420p_to_rgb(const uint8_t *yuv, int w, int h,
                             std::vector<uint8_t> &rgb) {
    const uint8_t *py = yuv;
    const uint8_t *pu = yuv + w * h;
    const uint8_t *pv = pu + (w * h) / 4;
    rgb.assign(static_cast<size_t>(w) * h * 3, 0);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            int yy = py[y * w + x] - 16;
            int uu = pu[(y / 2) * (w / 2) + (x / 2)] - 128;
            int vv = pv[(y / 2) * (w / 2) + (x / 2)] - 128;
            uint8_t *p = rgb.data() + (static_cast<size_t>(y) * w + x) * 3;
            p[0] = util_clamp((298 * yy + 409 * vv + 128) >> 8);
            p[1] = util_clamp((298 * yy - 100 * uu - 208 * vv + 128) >> 8);
            p[2] = util_clamp((298 * yy + 516 * uu + 128) >> 8);
        }
    }
    return rgb.data();
}
