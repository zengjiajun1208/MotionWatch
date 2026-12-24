#include "movie.hpp"

#include <cstdio>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/dict.h>
#include <libavutil/error.h>
}

#include "config.h"

namespace {
const char *av_err(int ret) {
    static char buf[AV_ERROR_MAX_STRING_SIZE];
    av_strerror(ret, buf, sizeof(buf));
    return buf;
}
}

struct cls_movie::Impl {
    AVFormatContext *oc = nullptr;
    const AVCodec *codec = nullptr;
    AVCodecContext *cc = nullptr;
    AVStream *st = nullptr;
    AVFrame *frame = nullptr;
    AVPacket *pkt = nullptr;
    int64_t pts = 0;
    int gop_cnt = 0;
    int w = 0, h = 0;
    bool running = false;
};

cls_movie::cls_movie() : p_(new Impl) {}
cls_movie::~cls_movie() { stop(); }
bool cls_movie::running() const { return p_->running; }

bool cls_movie::start(const std::string &path, int w, int h, int fps) {
#if CFG_MOVIE_OUTPUT
    stop();
    Impl &s = *p_;
    int ret = avformat_alloc_output_context2(
        &s.oc, nullptr, CFG_MOVIE_CONTAINER, path.c_str());
    if (ret < 0 || !s.oc) {
        LOGE("avformat_alloc_output_context2: %s", av_err(ret));
        return false;
    }

    s.codec = avcodec_find_encoder_by_name("libx264");
    bool use_crf = (s.codec != nullptr);
    if (!s.codec) s.codec = avcodec_find_encoder(AV_CODEC_ID_H264);
    if (!s.codec) s.codec = avcodec_find_encoder(AV_CODEC_ID_MPEG4);
    if (!s.codec) {
        LOGE("no usable video encoder");
        stop();
        return false;
    }

    s.st = avformat_new_stream(s.oc, nullptr);
    s.cc = avcodec_alloc_context3(s.codec);
    if (!s.st || !s.cc) {
        LOGE("cannot alloc stream/codec");
        stop();
        return false;
    }
    s.cc->codec_id = s.codec->id;
    s.cc->codec_type = AVMEDIA_TYPE_VIDEO;
    s.cc->width = w;
    s.cc->height = h;
    s.cc->time_base = AVRational{1, fps};
    s.cc->framerate = AVRational{fps, 1};
    s.cc->pix_fmt = AV_PIX_FMT_YUV420P;   /* 内部统一 420P，零拷贝 */
    s.cc->bit_rate = CFG_MOVIE_BPS;
    s.cc->gop_size = CFG_MOVIE_GOP;
    s.cc->max_b_frames = 0;
    if (s.oc->oformat->flags & AVFMT_GLOBALHEADER) {
        s.cc->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
    }

    AVDictionary *opts = nullptr;
    if (use_crf) {
        av_dict_set(&opts, "preset", "ultrafast", 0);
        av_dict_set(&opts, "tune", "zerolatency", 0);
    }
    ret = avcodec_open2(s.cc, s.codec, &opts);
    av_dict_free(&opts);
    if (ret < 0) {
        LOGE("avcodec_open2(%s): %s", s.codec->name, av_err(ret));
        stop();
        return false;
    }

    avcodec_parameters_from_context(s.st->codecpar, s.cc);
    s.st->time_base = s.cc->time_base;

    ret = avio_open(&s.oc->pb, path.c_str(), AVIO_FLAG_WRITE);
    if (ret < 0) {
        LOGE("avio_open: %s", av_err(ret));
        stop();
        return false;
    }
    if (avformat_write_header(s.oc, nullptr) < 0) {
        LOGE("avformat_write_header failed");
        stop();
        return false;
    }

    s.frame = av_frame_alloc();
    s.frame->format = AV_PIX_FMT_YUV420P;
    s.frame->width = w;
    s.frame->height = h;
    s.frame->linesize[0] = w;
    s.frame->linesize[1] = w / 2;
    s.frame->linesize[2] = w / 2;
    s.pkt = av_packet_alloc();
    s.w = w; s.h = h;
    s.pts = 0;
    s.gop_cnt = CFG_MOVIE_GOP - 1;   /* 首帧就是关键帧 */
    s.running = true;
    LOGI("movie start: %s (%s %dx%d @ %d)", path.c_str(),
         s.codec->name, w, h, fps);
    return true;
#else
    (void)path; (void)w; (void)h; (void)fps;
    return false;
#endif
}

bool cls_movie::write(const uint8_t *yuv) {
    Impl &s = *p_;
    if (!s.running) return false;
    uint8_t *base = const_cast<uint8_t *>(yuv);
    s.frame->data[0] = base;
    s.frame->data[1] = base + s.w * s.h;
    s.frame->data[2] = base + s.w * s.h + (s.w * s.h) / 4;
    s.frame->pts = s.pts++;

    ++s.gop_cnt;
    if (s.gop_cnt >= CFG_MOVIE_GOP) {
        s.frame->pict_type = AV_PICTURE_TYPE_I;
#ifdef AV_FRAME_FLAG_KEY
        s.frame->flags |= AV_FRAME_FLAG_KEY;
#endif
        s.gop_cnt = 0;
    } else {
        s.frame->pict_type = AV_PICTURE_TYPE_P;
    }

    int ret = avcodec_send_frame(s.cc, s.frame);
    if (ret < 0) {
        LOGE("avcodec_send_frame: %s", av_err(ret));
        return false;
    }
    while (true) {
        ret = avcodec_receive_packet(s.cc, s.pkt);
        if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF) break;
        if (ret < 0) {
            LOGE("avcodec_receive_packet: %s", av_err(ret));
            return false;
        }
        av_packet_rescale_ts(s.pkt, s.cc->time_base, s.st->time_base);
        s.pkt->stream_index = s.st->index;
        av_write_frame(s.oc, s.pkt);
        av_packet_unref(s.pkt);
    }
    return true;
}

void cls_movie::stop() {
    Impl &s = *p_;
    if (!s.running) {
        if (s.oc) {
            if (s.oc->pb) avio_closep(&s.oc->pb);
            avformat_free_context(s.oc);
        }
        if (s.frame) av_frame_free(&s.frame);
        if (s.pkt) av_packet_free(&s.pkt);
        if (s.cc) avcodec_free_context(&s.cc);
        s.oc = nullptr; s.cc = nullptr; s.st = nullptr;
        return;
    }

    /* 排空编码器，否则最后几帧丢失、容器文件尾不完整 */
    if (avcodec_send_frame(s.cc, nullptr) == 0) {
        while (true) {
            int ret = avcodec_receive_packet(s.cc, s.pkt);
            if (ret < 0) {
                av_packet_unref(s.pkt);
                break;
            }
            av_packet_rescale_ts(s.pkt, s.cc->time_base, s.st->time_base);
            s.pkt->stream_index = s.st->index;
            av_write_frame(s.oc, s.pkt);
            av_packet_unref(s.pkt);
        }
    }
    av_write_trailer(s.oc);
    if (s.oc->pb) avio_closep(&s.oc->pb);
    av_frame_free(&s.frame);
    av_packet_free(&s.pkt);
    avcodec_free_context(&s.cc);
    avformat_free_context(s.oc);
    s.oc = nullptr; s.cc = nullptr; s.st = nullptr;
    s.running = false;
    LOGI("movie end");
}
