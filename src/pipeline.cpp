// Dubshaker - FFmpeg decode/encode pipeline
// GPLv2

#include "pipeline.h"
#include "stabilizer.h"

#include <cstdio>
#include <vector>
#include <string>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/imgutils.h>
#include <libavutil/opt.h>
#include <libswscale/swscale.h>
}

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

struct DecoderCtx {
    AVFormatContext* fmt_ctx = nullptr;
    AVCodecContext* codec_ctx = nullptr;
    int video_stream_idx = -1;
    SwsContext* sws_gray = nullptr;
    SwsContext* sws_rgb = nullptr;

    ~DecoderCtx() {
        if (sws_gray) sws_freeContext(sws_gray);
        if (sws_rgb) sws_freeContext(sws_rgb);
        if (codec_ctx) avcodec_free_context(&codec_ctx);
        if (fmt_ctx) avformat_close_input(&fmt_ctx);
    }
};

struct EncoderCtx {
    AVFormatContext* fmt_ctx = nullptr;
    AVCodecContext* codec_ctx = nullptr;
    AVStream* stream = nullptr;
    int64_t next_pts = 0;

    ~EncoderCtx() {
        if (codec_ctx) avcodec_free_context(&codec_ctx);
        if (fmt_ctx) {
            if (fmt_ctx->pb) avio_closep(&fmt_ctx->pb);
            avformat_free_context(fmt_ctx);
        }
    }
};

static bool open_decoder(DecoderCtx& dec, const char* path) {
    if (avformat_open_input(&dec.fmt_ctx, path, nullptr, nullptr) < 0) {
        fprintf(stderr, "Cannot open input: %s\n", path);
        return false;
    }
    if (avformat_find_stream_info(dec.fmt_ctx, nullptr) < 0) {
        fprintf(stderr, "Cannot find stream info\n");
        return false;
    }

    for (unsigned i = 0; i < dec.fmt_ctx->nb_streams; i++) {
        if (dec.fmt_ctx->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_VIDEO) {
            dec.video_stream_idx = i;
            break;
        }
    }
    if (dec.video_stream_idx < 0) {
        fprintf(stderr, "No video stream found\n");
        return false;
    }

    auto* par = dec.fmt_ctx->streams[dec.video_stream_idx]->codecpar;
    const AVCodec* codec = avcodec_find_decoder(par->codec_id);
    if (!codec) {
        fprintf(stderr, "Unsupported codec\n");
        return false;
    }

    dec.codec_ctx = avcodec_alloc_context3(codec);
    avcodec_parameters_to_context(dec.codec_ctx, par);
    if (avcodec_open2(dec.codec_ctx, codec, nullptr) < 0) {
        fprintf(stderr, "Cannot open decoder\n");
        return false;
    }

    int w = dec.codec_ctx->width;
    int h = dec.codec_ctx->height;
    dec.sws_gray = sws_getContext(w, h, dec.codec_ctx->pix_fmt,
                                   w, h, AV_PIX_FMT_GRAY8,
                                   SWS_BILINEAR, nullptr, nullptr, nullptr);
    dec.sws_rgb = sws_getContext(w, h, dec.codec_ctx->pix_fmt,
                                  w, h, AV_PIX_FMT_BGR24,
                                  SWS_BILINEAR, nullptr, nullptr, nullptr);
    return true;
}

static bool open_encoder(EncoderCtx& enc, const char* path, int w, int h,
                          AVRational time_base, AVRational framerate) {
    avformat_alloc_output_context2(&enc.fmt_ctx, nullptr, nullptr, path);
    if (!enc.fmt_ctx) {
        fprintf(stderr, "Cannot create output context for: %s\n", path);
        return false;
    }

    const AVCodec* codec = avcodec_find_encoder(AV_CODEC_ID_H264);
    if (!codec) {
        fprintf(stderr, "H.264 encoder not found\n");
        return false;
    }

    enc.stream = avformat_new_stream(enc.fmt_ctx, nullptr);
    enc.codec_ctx = avcodec_alloc_context3(codec);
    enc.codec_ctx->width = w;
    enc.codec_ctx->height = h;
    enc.codec_ctx->time_base = time_base;
    enc.codec_ctx->framerate = framerate;
    enc.codec_ctx->pix_fmt = AV_PIX_FMT_YUV420P;
    enc.codec_ctx->gop_size = 12;

    av_opt_set(enc.codec_ctx->priv_data, "preset", "medium", 0);
    av_opt_set(enc.codec_ctx->priv_data, "crf", "18", 0);

    if (enc.fmt_ctx->oformat->flags & AVFMT_GLOBALHEADER)
        enc.codec_ctx->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;

    if (avcodec_open2(enc.codec_ctx, codec, nullptr) < 0) {
        fprintf(stderr, "Cannot open encoder\n");
        return false;
    }

    avcodec_parameters_from_context(enc.stream->codecpar, enc.codec_ctx);
    enc.stream->time_base = enc.codec_ctx->time_base;

    if (!(enc.fmt_ctx->oformat->flags & AVFMT_NOFILE)) {
        if (avio_open(&enc.fmt_ctx->pb, path, AVIO_FLAG_WRITE) < 0) {
            fprintf(stderr, "Cannot open output file: %s\n", path);
            return false;
        }
    }

    if (avformat_write_header(enc.fmt_ctx, nullptr) < 0) {
        fprintf(stderr, "Cannot write header\n");
        return false;
    }

    return true;
}

static bool encode_frame(EncoderCtx& enc, AVFrame* frame) {
    if (frame)
        frame->pts = enc.next_pts++;

    int ret = avcodec_send_frame(enc.codec_ctx, frame);
    if (ret < 0) return false;

    AVPacket* pkt = av_packet_alloc();
    while (ret >= 0) {
        ret = avcodec_receive_packet(enc.codec_ctx, pkt);
        if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF) break;
        if (ret < 0) { av_packet_free(&pkt); return false; }

        av_packet_rescale_ts(pkt, enc.codec_ctx->time_base, enc.stream->time_base);
        pkt->stream_index = enc.stream->index;
        av_interleaved_write_frame(enc.fmt_ctx, pkt);
        av_packet_unref(pkt);
    }
    av_packet_free(&pkt);
    return true;
}

int run_pipeline(const char* input_path, const char* output_path,
                 const StabilizerConfig& config) {
    DecoderCtx dec;
    if (!open_decoder(dec, input_path))
        return 1;

    int w = dec.codec_ctx->width;
    int h = dec.codec_ctx->height;
    auto* in_stream = dec.fmt_ctx->streams[dec.video_stream_idx];
    AVRational framerate = av_guess_frame_rate(dec.fmt_ctx, in_stream, nullptr);
    double fps = av_q2d(framerate);

    fprintf(stderr, "Input: %dx%d @ %.2f fps\n", w, h, fps);

    // ========== PASS 1: Motion analysis ==========
    FrameMotionLog motion_log;
    motion_log.width = w;
    motion_log.height = h;
    motion_log.fps = fps;

    if (config.pass_mode == PassMode::Pass2Only) {
        std::string log_path = config.log_path.empty()
            ? std::string(input_path) + ".deshaker.log"
            : config.log_path;
        if (!motion_log.load(log_path)) {
            fprintf(stderr, "Cannot load motion log: %s\n", log_path.c_str());
            return 1;
        }
        fprintf(stderr, "Loaded %zu frame motions from log\n", motion_log.motions.size());
    } else {
        fprintf(stderr, "Pass 1: Analyzing motion...\n");

        AVPacket* pkt = av_packet_alloc();
        AVFrame* frame = av_frame_alloc();
        AVFrame* gray_frame = av_frame_alloc();
        gray_frame->format = AV_PIX_FMT_GRAY8;
        gray_frame->width = w;
        gray_frame->height = h;
        av_frame_get_buffer(gray_frame, 0);

        std::vector<uint8_t> prev_gray(w * h, 0);
        std::vector<uint8_t> curr_gray(w * h, 0);
        int frame_count = 0;

        while (av_read_frame(dec.fmt_ctx, pkt) >= 0) {
            if (pkt->stream_index != dec.video_stream_idx) {
                av_packet_unref(pkt);
                continue;
            }
            if (avcodec_send_packet(dec.codec_ctx, pkt) < 0) {
                av_packet_unref(pkt);
                continue;
            }
            while (avcodec_receive_frame(dec.codec_ctx, frame) >= 0) {
                sws_scale(dec.sws_gray, frame->data, frame->linesize, 0, h,
                          gray_frame->data, gray_frame->linesize);

                memcpy(curr_gray.data(), gray_frame->data[0], w * h);

                if (frame_count > 0) {
                    GlobalMotion gm = estimate_motion(prev_gray.data(), curr_gray.data(),
                                                       w, h);
                    motion_log.motions.push_back(gm);
                } else {
                    motion_log.motions.push_back({0, 0, 0, 1.0});
                }

                std::swap(prev_gray, curr_gray);
                frame_count++;

                if (frame_count % 100 == 0)
                    fprintf(stderr, "  Analyzed %d frames\r", frame_count);
            }
            av_packet_unref(pkt);
        }

        fprintf(stderr, "  Analyzed %d frames total\n", frame_count);

        av_frame_free(&gray_frame);
        av_frame_free(&frame);
        av_packet_free(&pkt);

        std::string log_path = std::string(input_path) + ".deshaker.log";
        motion_log.save(log_path);
        fprintf(stderr, "Motion log saved to: %s\n", log_path.c_str());

        if (config.pass_mode == PassMode::Pass1Only)
            return 0;

        // Seek back to beginning for pass 2
        av_seek_frame(dec.fmt_ctx, dec.video_stream_idx, 0, AVSEEK_FLAG_BACKWARD);
        avcodec_flush_buffers(dec.codec_ctx);
    }

    // ========== PASS 2: Stabilization ==========
    fprintf(stderr, "Pass 2: Smoothing path and stabilizing...\n");

    auto smooth_motions = smooth_path(motion_log.motions, config.smoothness);

    EncoderCtx enc;
    AVRational tb = {framerate.den, framerate.num};
    if (!open_encoder(enc, output_path, w, h, tb, framerate))
        return 1;

    SwsContext* sws_out = sws_getContext(w, h, AV_PIX_FMT_BGR24,
                                          w, h, AV_PIX_FMT_YUV420P,
                                          SWS_BILINEAR, nullptr, nullptr, nullptr);

    AVPacket* pkt = av_packet_alloc();
    AVFrame* frame = av_frame_alloc();
    AVFrame* bgr_frame = av_frame_alloc();
    bgr_frame->format = AV_PIX_FMT_BGR24;
    bgr_frame->width = w;
    bgr_frame->height = h;
    av_frame_get_buffer(bgr_frame, 0);

    AVFrame* yuv_frame = av_frame_alloc();
    yuv_frame->format = AV_PIX_FMT_YUV420P;
    yuv_frame->width = w;
    yuv_frame->height = h;
    av_frame_get_buffer(yuv_frame, 0);

    GlobalMotion cumulative_raw = {0, 0, 0, 1.0};
    GlobalMotion cumulative_smooth = {0, 0, 0, 1.0};
    int frame_idx = 0;
    double zoom_scale = 1.0 + config.fixed_zoom_pct / 100.0;

    while (av_read_frame(dec.fmt_ctx, pkt) >= 0) {
        if (pkt->stream_index != dec.video_stream_idx) {
            av_packet_unref(pkt);
            continue;
        }
        if (avcodec_send_packet(dec.codec_ctx, pkt) < 0) {
            av_packet_unref(pkt);
            continue;
        }
        while (avcodec_receive_frame(dec.codec_ctx, frame) >= 0) {
            sws_scale(dec.sws_rgb, frame->data, frame->linesize, 0, h,
                      bgr_frame->data, bgr_frame->linesize);

            cv::Mat src(h, w, CV_8UC3, bgr_frame->data[0], bgr_frame->linesize[0]);
            cv::Mat dst(h, w, CV_8UC3);

            if (frame_idx < (int)smooth_motions.size()) {
                auto& raw = motion_log.motions[frame_idx];
                cumulative_raw.dx += raw.dx;
                cumulative_raw.dy += raw.dy;
                cumulative_raw.rotation += raw.rotation;

                cumulative_smooth.dx += smooth_motions[frame_idx].dx;
                cumulative_smooth.dy += smooth_motions[frame_idx].dy;
                cumulative_smooth.rotation += smooth_motions[frame_idx].rotation;

                GlobalMotion correction = compute_correction(cumulative_raw, cumulative_smooth);

                cv::Point2f center(w / 2.0f, h / 2.0f);
                cv::Mat T = cv::getRotationMatrix2D(center, correction.rotation, zoom_scale);
                T.at<double>(0, 2) += correction.dx;
                T.at<double>(1, 2) += correction.dy;

                cv::warpAffine(src, dst, T, src.size(), cv::INTER_LINEAR,
                               cv::BORDER_REFLECT_101);
            } else {
                src.copyTo(dst);
            }

            // Copy stabilized BGR back and convert to YUV for encoding
            memcpy(bgr_frame->data[0], dst.data, h * bgr_frame->linesize[0]);
            sws_scale(sws_out, bgr_frame->data, bgr_frame->linesize, 0, h,
                      yuv_frame->data, yuv_frame->linesize);

            if (!encode_frame(enc, yuv_frame)) {
                fprintf(stderr, "Encoding error at frame %d\n", frame_idx);
                break;
            }

            frame_idx++;
            if (frame_idx % 100 == 0)
                fprintf(stderr, "  Stabilized %d frames\r", frame_idx);
        }
        av_packet_unref(pkt);
    }

    // Flush encoder
    encode_frame(enc, nullptr);
    av_write_trailer(enc.fmt_ctx);

    sws_freeContext(sws_out);
    av_frame_free(&yuv_frame);
    av_frame_free(&bgr_frame);
    av_frame_free(&frame);
    av_packet_free(&pkt);

    fprintf(stderr, "  Stabilized %d frames total\n", frame_idx);
    fprintf(stderr, "Output written to: %s\n", output_path);

    return 0;
}
