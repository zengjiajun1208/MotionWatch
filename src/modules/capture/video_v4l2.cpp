#include "video_v4l2.hpp"

#include <cerrno>
#include <cstring>
#include <vector>

#include <fcntl.h>
#include <linux/videodev2.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#include "config.h"
#include "motion.hpp"
#include "video_convert.hpp"

namespace {

int xioctl(int fd, unsigned long req, void *arg) {
    int ret;
    do {
        ret = ::ioctl(fd, req, arg);
    } while (ret == -1 && errno == EINTR);  /* 被信号打断属于假失败 */
    return ret;
}

uint32_t fourcc_of(const char *name) {
    if (std::strcmp(name, "MJPG") == 0) return V4L2_PIX_FMT_MJPEG;
    if (std::strcmp(name, "YU12") == 0) return V4L2_PIX_FMT_YUV420;
    return V4L2_PIX_FMT_YUYV;
}

const char *fourcc_name(uint32_t f) {
    if (f == V4L2_PIX_FMT_MJPEG)  return "MJPG";
    if (f == V4L2_PIX_FMT_YUV420) return "YU12";
    if (f == V4L2_PIX_FMT_YUYV)   return "YUYV";
    return "UNKNOWN";
}

} // namespace

struct cls_v4l2cam::Impl {
    int fd = -1;
    uint32_t fmt = 0;
    int w = 0, h = 0;
    int held = -1;
    struct Buf { uint8_t *ptr = nullptr; size_t len = 0; };
    std::vector<Buf> bufs;

    void unmap_all() {
        for (auto &b : bufs) {
            if (b.ptr && b.len) ::munmap(b.ptr, b.len);
        }
        bufs.clear();
        held = -1;
    }
};

cls_v4l2cam::cls_v4l2cam() : p_(new Impl) {}
cls_v4l2cam::~cls_v4l2cam() { close(); }

int cls_v4l2cam::width() const { return p_->w; }
int cls_v4l2cam::height() const { return p_->h; }
size_t cls_v4l2cam::frame_size() const {
    return static_cast<size_t>(p_->w) * p_->h * 3 / 2;
}

void cls_v4l2cam::close() {
    if (p_->fd < 0) return;
    enum v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    xioctl(p_->fd, VIDIOC_STREAMOFF, &type);
    p_->unmap_all();
    ::close(p_->fd);
    p_->fd = -1;
}

bool cls_v4l2cam::open() {
    close();
    p_->fd = ::open(CFG_V4L2_DEVICE, O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (p_->fd < 0) {
        LOGE("open %s failed: %s", CFG_V4L2_DEVICE, std::strerror(errno));
        return false;
    }

    struct v4l2_capability cap;
    std::memset(&cap, 0, sizeof(cap));
    if (xioctl(p_->fd, VIDIOC_QUERYCAP, &cap) == -1 ||
        !(cap.capabilities & V4L2_CAP_VIDEO_CAPTURE) ||
        !(cap.capabilities & V4L2_CAP_STREAMING)) {
        LOGE("device does not support capture+streaming");
        close();
        return false;
    }

    const char *candidates[] = {CFG_V4L2_FORMAT, "YUYV", "MJPG", "YU12"};
    struct v4l2_format fmt;
    bool ok = false;
    for (const char *name : candidates) {
        std::memset(&fmt, 0, sizeof(fmt));
        fmt.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        fmt.fmt.pix.width = CFG_WIDTH;
        fmt.fmt.pix.height = CFG_HEIGHT;
        fmt.fmt.pix.field = V4L2_FIELD_ANY;
        fmt.fmt.pix.pixelformat = fourcc_of(name);
        if (xioctl(p_->fd, VIDIOC_S_FMT, &fmt) == 0 &&
            fmt.fmt.pix.pixelformat == fourcc_of(name)) {
            ok = true;
            break;
        }
    }
    if (!ok) {
        LOGE("VIDIOC_S_FMT: no supported pixel format");
        close();
        return false;
    }
    p_->w = static_cast<int>(fmt.fmt.pix.width);
    p_->h = static_cast<int>(fmt.fmt.pix.height);
    p_->fmt = fmt.fmt.pix.pixelformat;
    if (p_->w < 64 || p_->h < 64 || p_->w % 8 || p_->h % 8) {
        LOGW("unusual frame size %dx%d", p_->w, p_->h);
    }

    struct v4l2_streamparm parm;
    std::memset(&parm, 0, sizeof(parm));
    parm.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    parm.parm.capture.timeperframe.numerator = 1;
    parm.parm.capture.timeperframe.denominator = CFG_FRAMERATE;
    if (xioctl(p_->fd, VIDIOC_S_PARM, &parm) == -1) {
        LOGW("VIDIOC_S_PARM not supported, use device default");
    }

    struct v4l2_requestbuffers req;
    std::memset(&req, 0, sizeof(req));
    req.count = CFG_V4L2_BUFFERS;
    req.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    req.memory = V4L2_MEMORY_MMAP;
    if (xioctl(p_->fd, VIDIOC_REQBUFS, &req) == -1 || req.count < 2) {
        LOGE("VIDIOC_REQBUFS failed");
        close();
        return false;
    }

    p_->bufs.resize(req.count);
    for (unsigned int i = 0; i < req.count; ++i) {
        struct v4l2_buffer qb;
        std::memset(&qb, 0, sizeof(qb));
        qb.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        qb.memory = V4L2_MEMORY_MMAP;
        qb.index = i;
        if (xioctl(p_->fd, VIDIOC_QUERYBUF, &qb) == -1) {
            close(); return false;
        }
        void *ptr = ::mmap(nullptr, qb.length, PROT_READ | PROT_WRITE,
                           MAP_SHARED, p_->fd, qb.m.offset);
        if (ptr == MAP_FAILED) {
            close(); return false;
        }
        p_->bufs[i].ptr = static_cast<uint8_t *>(ptr);
        p_->bufs[i].len = qb.length;

        std::memset(&qb, 0, sizeof(qb));
        qb.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        qb.memory = V4L2_MEMORY_MMAP;
        qb.index = i;
        if (xioctl(p_->fd, VIDIOC_QBUF, &qb) == -1) {
            close(); return false;
        }
    }

    enum v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    if (xioctl(p_->fd, VIDIOC_STREAMON, &type) == -1) {
        LOGE("VIDIOC_STREAMON failed: %s", std::strerror(errno));
        close();
        return false;
    }
    LOGI("V4L2 opened: %s %dx%d %s @ %d fps, %zu mmap buffers",
         CFG_V4L2_DEVICE, p_->w, p_->h, fourcc_name(p_->fmt),
         CFG_FRAMERATE, p_->bufs.size());
    return true;
}

bool cls_v4l2cam::next(uint8_t *yuv) {
    if (p_->fd < 0) return false;
    const size_t fsz = frame_size();

    /* 先归还上一帧，再取新帧，保证 QBUF/DQBUF 成对 */
    if (p_->held >= 0) {
        struct v4l2_buffer qb;
        std::memset(&qb, 0, sizeof(qb));
        qb.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        qb.memory = V4L2_MEMORY_MMAP;
        qb.index = static_cast<unsigned int>(p_->held);
        if (xioctl(p_->fd, VIDIOC_QBUF, &qb) == -1) return false;
        p_->held = -1;
    }

    struct pollfd pfd;
    pfd.fd = p_->fd;
    pfd.events = POLLIN;
    pfd.revents = 0;
    if (::poll(&pfd, 1, CFG_V4L2_TIMEOUT_MS) <= 0) return false;
    if (!(pfd.revents & POLLIN)) return false;

    struct v4l2_buffer db;
    std::memset(&db, 0, sizeof(db));
    db.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    db.memory = V4L2_MEMORY_MMAP;
    if (xioctl(p_->fd, VIDIOC_DQBUF, &db) == -1) return false;
    if (db.index >= p_->bufs.size()) return false;

    p_->held = static_cast<int>(db.index);
    if (db.bytesused == 0) {
        std::memset(yuv, 128, fsz);
        return true;
    }
    const uint8_t *src = p_->bufs[db.index].ptr;
    const size_t len = db.bytesused;

    if (p_->fmt == V4L2_PIX_FMT_YUYV) {
        if (len < static_cast<size_t>(p_->w) * p_->h * 2) {
            std::memset(yuv, 128, fsz);
            return true;
        }
        conv_yuyv_to_yuv420p(yuv, src, p_->w, p_->h);
    } else if (p_->fmt == V4L2_PIX_FMT_YUV420) {
        conv_yu12_copy(yuv, src, len, fsz);
    } else {
        if (!conv_mjpg_to_yuv420p(yuv, src, len, p_->w, p_->h)) {
            std::memset(yuv, 128, fsz);
            LOGW("bad MJPEG frame, fill grey");
        }
    }
    return true;
}
