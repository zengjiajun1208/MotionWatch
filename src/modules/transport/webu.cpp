#include "webu.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>

#include <microhttpd.h>

#include "camera.hpp"
#include "config.h"

FrameHub g_hub;

int FrameHub::clients_now() {
    std::lock_guard<std::mutex> lk(mu);
    return clients;
}

void FrameHub::publish(const std::vector<uint8_t> &frame) {
    if (frame.empty()) return;
    std::lock_guard<std::mutex> lk(mu);
    if (clients == 0) return;
    jpeg = frame;
    ++seq;
    cv.notify_all();
}

void FrameHub::wake_all() { cv.notify_all(); }

namespace {

#if defined(MHD_VERSION) && MHD_VERSION >= 0x00097002
using AnswerResult = MHD_Result;
#else
using AnswerResult = int;
#endif

const char *kIndexHtml =
    "<!doctype html><html><head><meta charset=\"utf-8\">"
    "<title>motion_slim2</title></head>"
    "<body style=\"margin:0;background:#111;color:#eee;font-family:sans-serif\">"
    "<img src=\"/stream\" style=\"width:100%;max-width:960px;display:block;margin:auto\">"
    "<div style=\"text-align:center;padding:8px\">"
    "<a href=\"/static\" style=\"color:#8cf\">单帧</a> | "
    "<a href=\"/action/snapshot\" style=\"color:#8cf\">抓拍</a> | "
    "<a href=\"/action/pause\" style=\"color:#8cf\">暂停/恢复</a> | "
    "<a href=\"/action/event\" style=\"color:#8cf\">触发事件</a>"
    "</div></body></html>";

struct Conn {
    std::vector<uint8_t> buf;
    size_t pos = 0;
    uint64_t last_seq = 0;
    bool streaming = false;
};

} // namespace

struct cls_webu::Impl {
    MHD_Daemon *daemon = nullptr;
    bool auth_ok = false;

    static AnswerResult answer(void *cls, struct MHD_Connection *conn,
                               const char *url, const char *method,
                               const char *version, const char *upload_data,
                               size_t *upload_data_size, void **con_cls);
    static ssize_t reader(void *cls, uint64_t pos, char *buf, size_t max);
    static void completed(void *cls, struct MHD_Connection *conn,
                          void **con_cls, MHD_RequestTerminationCode toe);
};

AnswerResult cls_webu::Impl::answer(void *cls, struct MHD_Connection *conn,
                                    const char *url, const char *method,
                                    const char *version, const char *upload_data,
                                    size_t *upload_data_size, void **con_cls) {
    (void)version; (void)upload_data; (void)upload_data_size;
    cls_webu *web = static_cast<cls_webu *>(cls);

    if (*con_cls == nullptr) {
        *con_cls = new Conn();
        return MHD_YES;
    }
    Conn *c = static_cast<Conn *>(*con_cls);
    struct MHD_Response *resp = nullptr;

    if (std::strcmp(method, "GET") == 0 &&
        (std::strcmp(url, "/stream") == 0 || std::strcmp(url, "/mjpg") == 0)) {
        c->streaming = true;
        int cnt = 0;
        {
            std::lock_guard<std::mutex> lk(g_hub.mu);
            cnt = ++g_hub.clients;
        }
        resp = MHD_create_response_from_callback(
            MHD_SIZE_UNKNOWN, 1024, &Impl::reader, c, nullptr);
        if (!resp) return MHD_NO;
        std::string ct = std::string("multipart/x-mixed-replace; boundary=") +
                         CFG_WEB_BOUNDARY;
        MHD_add_response_header(resp, MHD_HTTP_HEADER_CONTENT_TYPE, ct.c_str());
        MHD_add_response_header(resp, "Cache-Control", "no-cache");
        LOGI("MJPEG client connected, clients=%d", cnt);
    } else if (std::strcmp(method, "GET") == 0 &&
               std::strcmp(url, "/static") == 0) {
        std::vector<uint8_t> jpg;
        {
            std::lock_guard<std::mutex> lk(g_hub.mu);
            jpg = g_hub.jpeg;
        }
        if (jpg.empty()) {
            const char *msg = "no frame yet";
            resp = MHD_create_response_from_buffer(
                std::strlen(msg), const_cast<char *>(msg), MHD_RESPMEM_PERSISTENT);
        } else {
            resp = MHD_create_response_from_buffer(
                jpg.size(), jpg.data(), MHD_RESPMEM_MUST_COPY);
            if (resp) MHD_add_response_header(resp, MHD_HTTP_HEADER_CONTENT_TYPE,
                                             "image/jpeg");
        }
    } else if (std::strcmp(method, "GET") == 0 &&
               std::strncmp(url, "/action/", 8) == 0) {
        const char *act = url + 8;
        std::string msg = "ok";
        cls_camera *cam = web->camera();
        if (std::strcmp(act, "snapshot") == 0 && CFG_WEB_ACTION_SNAPSHOT) {
            cam->snapshot_now();
        } else if (std::strcmp(act, "pause") == 0 && CFG_WEB_ACTION_PAUSE) {
            cam->toggle_pause();
        } else if (std::strcmp(act, "restart") == 0 && CFG_WEB_ACTION_RESTART) {
            cam->request_restart();
        } else if (std::strcmp(act, "event") == 0 && CFG_WEB_ACTION_EVENT) {
            cam->trigger_event();
        } else {
            msg = "action disabled";
        }
        resp = MHD_create_response_from_buffer(
            msg.size(), const_cast<char *>(msg.c_str()), MHD_RESPMEM_MUST_COPY);
        MHD_add_response_header(resp, MHD_HTTP_HEADER_CONTENT_TYPE,
                                "text/plain; charset=utf-8");
    } else {
        resp = MHD_create_response_from_buffer(
            std::strlen(kIndexHtml), const_cast<char *>(kIndexHtml),
            MHD_RESPMEM_PERSISTENT);
        MHD_add_response_header(resp, MHD_HTTP_HEADER_CONTENT_TYPE,
                                "text/html; charset=utf-8");
    }
    if (!resp) return MHD_NO;
    AnswerResult ret = MHD_queue_response(conn, MHD_HTTP_OK, resp);
    MHD_destroy_response(resp);
    return ret;
}

ssize_t cls_webu::Impl::reader(void *cls, uint64_t /*pos*/, char *out,
                               size_t max) {
    Conn *c = static_cast<Conn *>(cls);
    if (c->pos < c->buf.size()) {
        size_t n = std::min(max, c->buf.size() - c->pos);
        std::memcpy(out, c->buf.data() + c->pos, n);
        c->pos += n;
        return static_cast<ssize_t>(n);
    }

    std::unique_lock<std::mutex> lk(g_hub.mu);
    /* 阻塞等待新帧（最多 1s 超时重试），不要返回 0 —— 在 MHD 里 reader
       返回 0 会让连接被挂起且无法自动恢复，MJPEG 流会卡死在首帧之后。 */
    while (!g_hub.stop && g_hub.seq == c->last_seq) {
        g_hub.cv.wait_for(lk, std::chrono::seconds(1));
    }
    if (g_hub.stop) return MHD_CONTENT_READER_END_OF_STREAM;
    if (g_hub.jpeg.empty()) return MHD_CONTENT_READER_END_OF_STREAM;

    char head[160];
    int hlen = std::snprintf(head, sizeof(head),
                             "--%s\r\n"
                             "Content-type: image/jpeg\r\n"
                             "Content-Length: %zu\r\n\r\n",
                             CFG_WEB_BOUNDARY, g_hub.jpeg.size());
    if (hlen <= 0) return MHD_CONTENT_READER_END_OF_STREAM;
    c->buf.resize(static_cast<size_t>(hlen) + g_hub.jpeg.size() + 2);
    std::memcpy(c->buf.data(), head, hlen);
    std::memcpy(c->buf.data() + hlen, g_hub.jpeg.data(), g_hub.jpeg.size());
    std::memcpy(c->buf.data() + hlen + g_hub.jpeg.size(), "\r\n", 2);
    c->pos = 0;
    c->last_seq = g_hub.seq;
    lk.unlock();

    size_t n = std::min(max, c->buf.size());
    std::memcpy(out, c->buf.data(), n);
    c->pos = n;
    return static_cast<ssize_t>(n);
}

void cls_webu::Impl::completed(void *cls, struct MHD_Connection *,
                               void **con_cls, MHD_RequestTerminationCode) {
    (void)cls;
    Conn *c = con_cls ? static_cast<Conn *>(*con_cls) : nullptr;
    if (!c) return;
    if (c->streaming) {
        int cnt = 0;
        {
            std::lock_guard<std::mutex> lk(g_hub.mu);
            if (g_hub.clients > 0) --g_hub.clients;
            cnt = g_hub.clients;
        }
        LOGI("MJPEG client disconnected, clients=%d", cnt);
    }
    delete c;
    *con_cls = nullptr;
}

cls_webu::cls_webu(cls_camera *cam) : p_(new Impl), cam_(cam) {}
cls_webu::~cls_webu() { shutdown(); }

bool cls_webu::startup() {
    {
        std::lock_guard<std::mutex> lk(g_hub.mu);
        g_hub.stop = false;
        g_hub.clients = 0;
        g_hub.seq = 0;
        g_hub.jpeg.clear();
    }
    p_->daemon = MHD_start_daemon(
        MHD_USE_INTERNAL_POLLING_THREAD,
        static_cast<uint16_t>(CFG_WEB_PORT), nullptr, nullptr,
        &Impl::answer, this,
        MHD_OPTION_NOTIFY_COMPLETED, &Impl::completed, this,
        MHD_OPTION_END);
    if (!p_->daemon) {
        LOGE("MHD_start_daemon failed on port %d", CFG_WEB_PORT);
        return false;
    }
    LOGI("HTTP browse: http://0.0.0.0:%d/ (or /stream)", CFG_WEB_PORT);
    return true;
}

void cls_webu::shutdown() {
    if (!p_->daemon) return;
    {
        std::lock_guard<std::mutex> lk(g_hub.mu);
        g_hub.stop = true;
    }
    g_hub.wake_all();
    MHD_stop_daemon(p_->daemon);
    p_->daemon = nullptr;
}
