// SPDX-License-Identifier: GPL-3.0-or-later
// Reads and sets libav struct fields for Blood. Their layout changes between
// major versions, so only code compiled against the headers may touch them.
// Everything that is a plain libav call is made from src/av.blood instead.
#include <libavcodec/avcodec.h>
#include <libavfilter/avfilter.h>
#include <libavfilter/buffersink.h>
#include <libavfilter/buffersrc.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/cpu.h>
#include <libavutil/display.h>
#include <libavutil/hwcontext.h>
#include <libavutil/pixdesc.h>
#include <libswscale/swscale.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static uint64_t put_text(const char *s, uint8_t *out, size_t cap) {
    size_t n = s ? strlen(s) : 0;
    if (n > cap) n = cap;
    memcpy(out, s ? s : "", n);
    return n;
}

// ---- file

AVFormatContext *bleep_av_open(const char *path) {
    AVFormatContext *f = NULL;
    if (avformat_open_input(&f, path, NULL, NULL) < 0) return NULL;
    if (avformat_find_stream_info(f, NULL) < 0) {
        avformat_close_input(&f);
        return NULL;
    }
    return f;
}

void bleep_av_close(AVFormatContext *f) { avformat_close_input(&f); }

// Films and songs may start at any timestamp, and bleep counts from the first one. A file with
// only subtitles counts from the start of its film.
static int64_t start_us(const AVFormatContext *f) {
    for (unsigned i = 0; i < f->nb_streams; i++) {
        enum AVMediaType t = f->streams[i]->codecpar->codec_type;
        if (t == AVMEDIA_TYPE_VIDEO || t == AVMEDIA_TYPE_AUDIO) return f->start_time == AV_NOPTS_VALUE ? 0 : f->start_time;
    }
    return 0;
}

static int64_t to_ms(const AVFormatContext *f, int32_t i, int64_t ts) {
    if (ts == AV_NOPTS_VALUE) return 0;
    return (av_rescale_q(ts, f->streams[i]->time_base, AV_TIME_BASE_Q) - start_us(f)) / 1000;
}

// -1 when the container does not say.
int64_t bleep_av_duration_ms(const AVFormatContext *f) {
    return f->duration == AV_NOPTS_VALUE ? -1 : f->duration / (AV_TIME_BASE / 1000);
}

// Lands on the last keyframe at or before `ms`.
int32_t bleep_av_seek(AVFormatContext *f, int64_t ms) {
    return av_seek_frame(f, -1, start_us(f) + ms * 1000, AVSEEK_FLAG_BACKWARD);
}

// ---- streams

int32_t bleep_av_stream_count(const AVFormatContext *f) { return (int32_t)f->nb_streams; }

// Matches the order of Kind in src/av.blood.
int32_t bleep_av_stream_kind(const AVFormatContext *f, int32_t i) {
    const AVStream *s = f->streams[i];
    if (s->disposition & AV_DISPOSITION_ATTACHED_PIC) return 3;
    switch (s->codecpar->codec_type) {
    case AVMEDIA_TYPE_VIDEO: return 0;
    case AVMEDIA_TYPE_AUDIO: return 1;
    case AVMEDIA_TYPE_SUBTITLE: return 2;
    default: return 4;
    }
}

int32_t bleep_av_stream_is_default(const AVFormatContext *f, int32_t i) {
    return !!(f->streams[i]->disposition & AV_DISPOSITION_DEFAULT);
}

// Both write text without a NUL and return its length. `i` of -1 means the file itself.
uint64_t bleep_av_stream_codec(const AVFormatContext *f, int32_t i, uint8_t *out, size_t cap) {
    return put_text(avcodec_get_name(f->streams[i]->codecpar->codec_id), out, cap);
}

uint64_t bleep_av_tag(const AVFormatContext *f, int32_t i, const char *key, uint8_t *out, size_t cap) {
    const AVDictionaryEntry *e = av_dict_get(i < 0 ? f->metadata : f->streams[i]->metadata, key, NULL, 0);
    return put_text(e ? e->value : NULL, out, cap);
}

// Makes the demuxer skip every stream but these two.
void bleep_av_keep(AVFormatContext *f, int32_t a, int32_t b) {
    for (int32_t i = 0; i < (int32_t)f->nb_streams; i++)
        f->streams[i]->discard = i == a || i == b ? AVDISCARD_DEFAULT : AVDISCARD_ALL;
}

// The embedded cover. Owned by `f`.
AVPacket *bleep_av_cover(AVFormatContext *f, int32_t i) { return &f->streams[i]->attached_pic; }

// ---- photos made of tiles, as phones write HEIC

static const AVStreamGroup *tiles(const AVFormatContext *f) {
    const AVStreamGroup *first = NULL;
    for (unsigned i = 0; i < f->nb_stream_groups; i++) {
        const AVStreamGroup *g = f->stream_groups[i];
        if (g->type != AV_STREAM_GROUP_PARAMS_TILE_GRID) continue;
        if (g->disposition & AV_DISPOSITION_DEFAULT) return g;
        if (!first) first = g;
    }
    return first;
}

// 0 for a file that is not one. The calls below need a file that is.
int32_t bleep_av_tile_count(const AVFormatContext *f) {
    const AVStreamGroup *g = tiles(f);
    return g ? (int32_t)g->params.tile_grid->nb_tiles : 0;
}

int32_t bleep_av_tile_stream(const AVFormatContext *f, int32_t k) {
    const AVStreamGroup *g = tiles(f);
    return g->streams[g->params.tile_grid->offsets[k].idx]->index;
}

static uint64_t two(int a, int b) { return (uint64_t)(uint32_t)a << 32 | (uint32_t)b; }

// Left << 32 | top of tile `k` on the canvas.
uint64_t bleep_av_tile_at(const AVFormatContext *f, int32_t k) {
    const AVStreamGroupTileGrid *t = tiles(f)->params.tile_grid;
    return two(t->offsets[k].horizontal, t->offsets[k].vertical);
}

// The part of the canvas that is the photo: left << 32 | top, and width << 32 | height.
uint64_t bleep_av_tiles_from(const AVFormatContext *f) {
    const AVStreamGroupTileGrid *t = tiles(f)->params.tile_grid;
    return two(t->horizontal_offset, t->vertical_offset);
}
uint64_t bleep_av_tiles_size(const AVFormatContext *f) {
    const AVStreamGroupTileGrid *t = tiles(f)->params.tile_grid;
    return two(t->width, t->height);
}

static int32_t orient(const int32_t *matrix) {
    int32_t m[9];
    if (!matrix) return 0;
    memcpy(m, matrix, sizeof m);
    int mirrored = (double)m[0] * m[4] < (double)m[1] * m[3];
    if (mirrored) av_display_matrix_flip(m, 1, 0);
    double ccw = av_display_rotation_get(m);
    return (isnan(ccw) ? 0 : (int32_t)lround(-ccw / 90) & 3) | mirrored << 2;
}

int32_t bleep_av_tiles_turns(const AVFormatContext *f) {
    const AVStreamGroupTileGrid *t = tiles(f)->params.tile_grid;
    const AVPacketSideData *sd = av_packet_side_data_get(t->coded_side_data, t->nb_coded_side_data, AV_PKT_DATA_DISPLAYMATRIX);
    return orient(sd ? (const int32_t *)sd->data : NULL);
}

// ---- decoding

// From 1280x720 on the graphics chip saves a good part of the work. More threads than this
// only take memory: with one for each of 16 cores a 4K film needed 960 MB.
enum { GPU_PIXELS = 1280 * 720, THREADS = 8 };

AVCodecContext *bleep_av_decoder(const AVFormatContext *f, int32_t i) {
    const AVCodecParameters *par = f->streams[i]->codecpar;
    const AVCodec *codec = avcodec_find_decoder(par->codec_id);
    AVCodecContext *c = codec ? avcodec_alloc_context3(codec) : NULL;
    if (!c) return NULL;
    c->thread_count = FFMIN(av_cpu_count(), THREADS);
    c->pkt_timebase = f->streams[i]->time_base;
    // Old subtitle files are often not UTF-8. src/subs.blood converts them.
    c->sub_charenc_mode = FF_SUB_CHARENC_MODE_IGNORE;
    // libav goes on without the chip when it cannot take the file.
    if ((int64_t)par->width * par->height >= GPU_PIXELS)
        av_hwdevice_ctx_create(&c->hw_device_ctx, AV_HWDEVICE_TYPE_VIDEOTOOLBOX, NULL, NULL, 0);
    if (avcodec_parameters_to_context(c, par) < 0 || avcodec_open2(c, codec, NULL) < 0) avcodec_free_context(&c);
    return c;
}

// libav takes AVFoo ** to clear the caller's pointer, which a Blood handle has no use for.
void bleep_av_decoder_free(AVCodecContext *c) { avcodec_free_context(&c); }
void bleep_av_packet_free(AVPacket *p) { av_packet_free(&p); }
void bleep_av_frame_free(AVFrame *fr) { av_frame_free(&fr); }

int32_t bleep_av_packet_stream(const AVPacket *p) { return p->stream_index; }
int64_t bleep_av_packet_ms(const AVFormatContext *f, const AVPacket *p) { return to_ms(f, p->stream_index, p->pts); }
int64_t bleep_av_packet_len_ms(const AVFormatContext *f, const AVPacket *p) {
    return av_rescale_q(p->duration, f->streams[p->stream_index]->time_base, (AVRational){1, 1000});
}

// -1 when neither the frame nor its container knows. Raw streams have no clock.
int64_t bleep_av_frame_ms(const AVFormatContext *f, int32_t i, const AVFrame *fr) {
    return fr->best_effort_timestamp == AV_NOPTS_VALUE ? -1 : to_ms(f, i, fr->best_effort_timestamp);
}

// Falls back to the stream's average rate.
int64_t bleep_av_frame_len_ms(const AVFormatContext *f, int32_t i, const AVFrame *fr) {
    const AVStream *st = f->streams[i];
    if (fr->duration > 0) return av_rescale_q(fr->duration, st->time_base, (AVRational){1, 1000});
    return st->avg_frame_rate.num > 0 ? av_rescale(1000, st->avg_frame_rate.den, st->avg_frame_rate.num) : 0;
}

// Decodes a text subtitle into ASS event lines separated by '\n'. Returns the
// length, 0 for nothing to show, -1 for a picture subtitle.
int64_t bleep_av_subtitle(AVCodecContext *c, AVPacket *p, uint8_t *out, size_t cap) {
    AVSubtitle sub;
    int got = 0;
    if (avcodec_decode_subtitle2(c, &sub, &got, p) < 0 || !got) return 0;
    int64_t n = 0;
    for (unsigned r = 0; r < sub.num_rects; r++) {
        if (!sub.rects[r]->ass) {
            n = -1;
            break;
        }
        if (n && (size_t)n < cap) out[n++] = '\n';
        n += (int64_t)put_text(sub.rects[r]->ass, out + n, cap - (size_t)n);
    }
    avsubtitle_free(&sub);
    return n;
}

// ---- pictures

// Width << 32 | height as it should be shown, before any rotation.
uint64_t bleep_av_frame_size(const AVFrame *fr) {
    AVRational sar = fr->sample_aspect_ratio;
    uint64_t w = (uint64_t)fr->width;
    if (sar.num > 0 && sar.den > 0) w = (uint64_t)av_rescale(fr->width, sar.num, sar.den);
    return (w ? w : 1) << 32 | (uint32_t)fr->height;
}

// What puts the picture upright: clockwise quarter turns, plus 4 to mirror it left to right
// after them. Phones store this in EXIF or the container.
int32_t bleep_av_frame_turns(const AVFrame *fr) {
    const AVFrameSideData *sd = av_frame_get_side_data(fr, AV_FRAME_DATA_DISPLAYMATRIX);
    return orient(sd ? (const int32_t *)sd->data : NULL);
}

// 1 when the graphics chip decoded it.
int32_t bleep_av_frame_is_gpu(const AVFrame *fr) { return fr->hw_frames_ctx != NULL; }

struct bleep_scaler {
    struct SwsContext *size, *color;
    AVFrame *small;
};

void bleep_av_scaler_free(struct bleep_scaler *s) {
    sws_freeContext(s->size);
    sws_freeContext(s->color);
    av_frame_free(&s->small);
    av_free(s);
}

struct bleep_scaler *bleep_av_scaler(void) {
    struct bleep_scaler *s = av_mallocz(sizeof *s);
    if (!s) return NULL;
    s->size = sws_alloc_context();
    s->color = sws_alloc_context();
    s->small = av_frame_alloc();
    if (!s->size || !s->color || !s->small) {
        bleep_av_scaler_free(s);
        return NULL;
    }
    s->size->threads = s->color->threads = 0; // one per core
    return s;
}

// Turning HDR into the colors of a terminal is slow, so it is done on a picture that is small already.
static const AVFrame *shrunk(struct bleep_scaler *s, const AVFrame *src, int w, int h) {
    if ((int64_t)src->width * src->height <= (int64_t)w * h * 3 / 2) return src;
    AVFrame *to = s->small;
    if (to->width != w || to->height != h) {
        av_frame_unref(to);
        to->format = AV_PIX_FMT_YUV444P10;
        to->width = w;
        to->height = h;
        if (av_frame_get_buffer(to, 0) < 0) return src;
    }
    to->colorspace = src->colorspace;
    to->color_range = src->color_range;
    to->color_primaries = src->color_primaries;
    to->color_trc = src->color_trc;
    return sws_scale_frame(s->size, to, src) < 0 ? src : to;
}

// Scales into packed 8-bit RGB (`bpp` 3) or straight-alpha RGBA (`bpp` 4). 0 on success.
int32_t bleep_av_scale(struct bleep_scaler *s, AVFrame *src, uint32_t w, uint32_t h, uint32_t bpp, uint8_t *out, size_t len) {
    if (len < (size_t)w * h * bpp) return -1;
    int rc = -1;
    AVFrame *dst = av_frame_alloc(), *soft = av_frame_alloc();
    if (!dst || !soft) goto done;
    if (src->hw_frames_ctx) {
        if (av_hwframe_transfer_data(soft, src, 0) < 0 || av_frame_copy_props(soft, src) < 0) goto done;
        src = soft;
    }
    // Untagged video follows the usual rule: BT.709 for HD, BT.601 below.
    if (src->colorspace == AVCOL_SPC_UNSPECIFIED)
        src->colorspace = src->height >= 720 ? AVCOL_SPC_BT709 : AVCOL_SPC_SMPTE170M;
    int hdr = src->color_trc == AVCOL_TRC_SMPTE2084 || src->color_trc == AVCOL_TRC_ARIB_STD_B67;
    dst->format = bpp == 4 ? AV_PIX_FMT_RGBA : AV_PIX_FMT_RGB24;
    dst->width = (int)w;
    dst->height = (int)h;
    dst->colorspace = AVCOL_SPC_RGB;
    dst->color_range = AVCOL_RANGE_JPEG;
    dst->color_primaries = hdr ? AVCOL_PRI_BT709 : src->color_primaries;
    dst->color_trc = hdr ? AVCOL_TRC_IEC61966_2_1 : src->color_trc;
    dst->data[0] = out;
    dst->linesize[0] = (int)(w * bpp);
    rc = sws_scale_frame(s->color, dst, hdr ? shrunk(s, src, (int)w, (int)h) : src);
done:
    av_frame_free(&dst);
    av_frame_free(&soft);
    return rc < 0 ? rc : 0;
}

// ---- sound

// Turns decoded frames into 48 kHz stereo f32 at another tempo and the same pitch.
struct bleep_tempo {
    AVFilterGraph *graph;
    AVFilterContext *src, *sink;
};

void bleep_av_tempo_free(struct bleep_tempo *t) {
    avfilter_graph_free(&t->graph);
    av_free(t);
}

// `like` is the first decoded frame, `percent` the speed: 25 to 200.
struct bleep_tempo *bleep_av_tempo(const AVFrame *like, uint32_t percent) {
    static const char tail[] = "aresample=48000,aformat=sample_fmts=flt:channel_layouts=stereo";
    char layout[128], in[256], chain[256];
    double speed = percent / 100.0;
    struct bleep_tempo *t = av_mallocz(sizeof *t);
    AVFilterInOut *outs = avfilter_inout_alloc(), *ins = avfilter_inout_alloc();
    if (!t || !outs || !ins || !(t->graph = avfilter_graph_alloc())) goto fail;

    // atempo reaches down to 0.5, so a quarter takes two.
    if (percent == 100) snprintf(chain, sizeof chain, "%s", tail);
    else if (percent >= 50) snprintf(chain, sizeof chain, "atempo=%.2f,%s", speed, tail);
    else snprintf(chain, sizeof chain, "atempo=0.5,atempo=%.2f,%s", speed / 0.5, tail);

    if (av_channel_layout_describe(&like->ch_layout, layout, sizeof layout) < 0) goto fail;
    snprintf(in, sizeof in, "sample_rate=%d:sample_fmt=%s:channel_layout=%s", like->sample_rate,
             av_get_sample_fmt_name(like->format), layout);
    if (avfilter_graph_create_filter(&t->src, avfilter_get_by_name("abuffer"), "in", in, NULL, t->graph) < 0) goto fail;
    if (avfilter_graph_create_filter(&t->sink, avfilter_get_by_name("abuffersink"), "out", NULL, NULL, t->graph) < 0) goto fail;
    outs->name = av_strdup("in");
    outs->filter_ctx = t->src;
    ins->name = av_strdup("out");
    ins->filter_ctx = t->sink;
    if (avfilter_graph_parse_ptr(t->graph, chain, &ins, &outs, NULL) < 0) goto fail;
    if (avfilter_graph_config(t->graph, NULL) < 0) goto fail;
    avfilter_inout_free(&ins);
    avfilter_inout_free(&outs);
    return t;
fail:
    avfilter_inout_free(&ins);
    avfilter_inout_free(&outs);
    if (t) bleep_av_tempo_free(t);
    return NULL;
}

// Takes the frame's contents. NULL marks the end and lets the last samples out.
int32_t bleep_av_tempo_push(struct bleep_tempo *t, AVFrame *fr) { return av_buffersrc_add_frame(t->src, fr); }

// Fills `fr` with converted samples and returns how many floats it holds, or -1 when more input is needed.
int64_t bleep_av_tempo_pull(struct bleep_tempo *t, AVFrame *fr) {
    av_frame_unref(fr);
    return av_buffersink_get_frame(t->sink, fr) < 0 ? -1 : (int64_t)fr->nb_samples * 2;
}

void bleep_av_frame_samples(const AVFrame *fr, float *out, size_t len) {
    size_t have = (size_t)fr->nb_samples * 2;
    memcpy(out, fr->data[0], (len < have ? len : have) * sizeof(float));
}
