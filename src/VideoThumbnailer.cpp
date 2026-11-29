#include "VideoThumbnailer.hpp"

extern "C"
{
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libswscale/swscale.h>
}
#include <QFile>
#include <QImage>
#include <memory>

namespace
{
struct FmtClose
{
    void operator()(AVFormatContext *p) const
    {
        avformat_close_input(&p);
    }
};
struct CodecFree
{
    void operator()(AVCodecContext *p) const
    {
        avcodec_free_context(&p);
    }
};
struct FrameFree
{
    void operator()(AVFrame *p) const
    {
        av_frame_free(&p);
    }
};
struct PacketFree
{
    void operator()(AVPacket *p) const
    {
        av_packet_free(&p);
    }
};
struct SwsFree
{
    void operator()(SwsContext *p) const
    {
        sws_freeContext(p);
    }
};
} // namespace

QImage
videoThumbnail(const QString &path, int targetWidth)
{
#ifdef NAVI_HAS_FFMPEG
    // 1. Open container
    AVFormatContext *raw = nullptr;
    if (avformat_open_input(&raw, QFile::encodeName(path).constData(), nullptr,
                            nullptr)
        < 0)
        return {};
    std::unique_ptr<AVFormatContext, FmtClose> fmt(raw);
    if (avformat_find_stream_info(fmt.get(), nullptr) < 0)
        return {};

    // 2. Find video stream + decoder
    const AVCodec *codec = nullptr;
    const int si
        = av_find_best_stream(fmt.get(), AVMEDIA_TYPE_VIDEO, -1, -1, &codec, 0);
    if (si < 0)
        return {};

    std::unique_ptr<AVCodecContext, CodecFree> dec(
        avcodec_alloc_context3(codec));
    if (!dec
        || avcodec_parameters_to_context(dec.get(), fmt->streams[si]->codecpar)
               < 0)
        return {};
    dec->thread_count = 0; // let FFmpeg pick
    if (avcodec_open2(dec.get(), codec, nullptr) < 0)
        return {};

    // 3. Seek to ~10% (skips black intros)
    if (fmt->duration > 0)
    {
        const int64_t ts = fmt->duration / 10; // AV_TIME_BASE units
        if (avformat_seek_file(fmt.get(), -1, INT64_MIN, ts, ts, 0) >= 0)
            avcodec_flush_buffers(dec.get());
    }

    // 4. Decode the first frame after the seek point
    std::unique_ptr<AVPacket, PacketFree> pkt(av_packet_alloc());
    std::unique_ptr<AVFrame, FrameFree> frame(av_frame_alloc());
    bool got = false;
    while (!got && av_read_frame(fmt.get(), pkt.get()) >= 0)
    {
        if (pkt->stream_index == si
            && avcodec_send_packet(dec.get(), pkt.get()) >= 0)
            got = avcodec_receive_frame(dec.get(), frame.get()) == 0;
        av_packet_unref(pkt.get());
    }
    if (!got) // flush decoder (short files)
    {
        avcodec_send_packet(dec.get(), nullptr);
        got = avcodec_receive_frame(dec.get(), frame.get()) == 0;
    }
    if (!got)
        return {};

    // 5. Scale + convert to RGB straight into a QImage
    const int w = frame->width, h = frame->height;
    const int tw = std::min(targetWidth, w);
    const int th = std::max(1, int(int64_t(h) * tw / w));

    std::unique_ptr<SwsContext, SwsFree> sws(sws_getContext(
        w, h, static_cast<AVPixelFormat>(frame->format), tw, th,
        AV_PIX_FMT_RGB24, SWS_BILINEAR, nullptr, nullptr, nullptr));
    if (!sws)
        return {};

    QImage img(tw, th, QImage::Format_RGB888);
    uint8_t *dstData[4] = {img.bits(), nullptr, nullptr, nullptr};
    int dstStride[4]    = {int(img.bytesPerLine()), 0, 0, 0};
    sws_scale(sws.get(), frame->data, frame->linesize, 0, h, dstData,
              dstStride);
    return img;
#else
    return {};
#endif
}
