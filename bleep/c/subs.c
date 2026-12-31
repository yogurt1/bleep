// SPDX-License-Identifier: GPL-3.0-or-later
// Subtitles that are drawn into the picture: styled ones through libass, and the
// ones that are pictures themselves (Blu-ray, DVD). src/video.blood owns the handle.
#include <ass/ass.h>
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <stdint.h>
#include <string.h>

// A decoded set of pictures. Another set or an empty one ends it, or its own time.
struct set {
    int64_t from, to;
    int w, h; // of the screen the pictures were made for
    AVSubtitle sub;
};

struct bleep_subs {
    ASS_Library *lib;
    ASS_Renderer *renderer;
    ASS_Track *track; // NULL for picture subtitles
    struct set *sets;
    int count, room;
};

static void quiet(int level, const char *fmt, va_list args, void *data) {
    (void)level;
    (void)fmt;
    (void)args;
    (void)data;
}

// Forgets the pictures read so far. After a seek they are read again.
void bleep_subs_flush(struct bleep_subs *s) {
    for (int i = 0; i < s->count; i++) avsubtitle_free(&s->sets[i].sub);
    s->count = 0;
}

void bleep_subs_free(struct bleep_subs *s) {
    bleep_subs_flush(s);
    av_free(s->sets);
    if (s->track) ass_free_track(s->track);
    if (s->renderer) ass_renderer_done(s->renderer);
    if (s->lib) ass_library_done(s->lib);
    av_free(s);
}

static struct bleep_subs *styled(void) {
    struct bleep_subs *s = av_mallocz(sizeof *s);
    if (!s || !(s->lib = ass_library_init())) goto fail;
    ass_set_message_cb(s->lib, quiet, NULL);
    ass_set_extract_fonts(s->lib, 1);
    if (!(s->renderer = ass_renderer_init(s->lib))) goto fail;
    return s;
fail:
    if (s) bleep_subs_free(s);
    return NULL;
}

// Without a single font libass draws nothing, not even shapes.
static int has_font(struct bleep_subs *s) {
    ASS_Track *t = ass_new_track(s->lib);
    if (!t) return 0;
    int e = ass_alloc_event(t);
    if (e >= 0) {
        t->events[e].Duration = 1000;
        t->events[e].Text = strdup("x");
    }
    ass_set_frame_size(s->renderer, 640, 480);
    int drawn = ass_render_frame(s->renderer, t, 1, NULL) != NULL;
    ass_free_track(t);
    return drawn;
}

// NULL when the words have to be shown some other way.
static struct bleep_subs *ready(struct bleep_subs *s) {
    // Fonts are looked up here, after the ones the file brings are known.
    if (s->track) ass_set_fonts(s->renderer, NULL, "sans-serif", ASS_FONTPROVIDER_AUTODETECT, NULL, 1);
    if (s->track && has_font(s)) return s;
    bleep_subs_free(s);
    return NULL;
}

// Subtitles of stream `i`. The file's fonts are attachments, already read when it was opened.
struct bleep_subs *bleep_subs_stream(const AVFormatContext *f, int32_t i) {
    const AVCodecParameters *par = f->streams[i]->codecpar;
    const AVCodecDescriptor *d = avcodec_descriptor_get(par->codec_id);
    if (d && d->props & AV_CODEC_PROP_BITMAP_SUB) return av_mallocz(sizeof(struct bleep_subs));
    struct bleep_subs *s = styled();
    if (!s) return NULL;
    for (unsigned k = 0; k < f->nb_streams; k++) {
        const AVStream *a = f->streams[k];
        const AVDictionaryEntry *name = av_dict_get(a->metadata, "filename", NULL, 0);
        int font = a->codecpar->codec_id == AV_CODEC_ID_TTF || a->codecpar->codec_id == AV_CODEC_ID_OTF;
        if (font && name) ass_add_font(s->lib, name->value, (const char *)a->codecpar->extradata, a->codecpar->extradata_size);
    }
    s->track = ass_new_track(s->lib);
    if (s->track) ass_process_codec_private(s->track, (const char *)par->extradata, par->extradata_size);
    return ready(s);
}

// One line of bleep_av_subtitle. A line read twice after a seek is kept once.
void bleep_subs_line(struct bleep_subs *s, const char *line, size_t len, int64_t ms, int64_t len_ms) {
    ass_process_chunk(s->track, line, (int)len, ms, len_ms);
}

void bleep_subs_pictures(struct bleep_subs *s, AVCodecContext *c, AVPacket *p, int64_t ms) {
    AVSubtitle sub;
    int got = 0;
    if (avcodec_decode_subtitle2(c, &sub, &got, p) < 0 || !got) return;
    int64_t from = ms + sub.start_display_time;
    if (s->count && s->sets[s->count - 1].to > from) s->sets[s->count - 1].to = from;
    if (!sub.num_rects) {
        avsubtitle_free(&sub);
        return;
    }
    if (s->count == s->room) {
        int room = s->room ? s->room * 2 : 16;
        struct set *more = av_realloc_array(s->sets, (size_t)room, sizeof *more);
        if (!more) {
            avsubtitle_free(&sub);
            return;
        }
        s->sets = more;
        s->room = room;
    }
    int open = sub.end_display_time == UINT32_MAX || sub.end_display_time <= sub.start_display_time;
    s->sets[s->count++] = (struct set){from, open ? INT64_MAX : ms + sub.end_display_time, c->width, c->height, sub};
}

static uint8_t mix(uint8_t under, uint32_t over, uint32_t a) { return (uint8_t)((under * (255 - a) + over * a + 127) / 255); }

static void draw_glyphs(const ASS_Image *im, int w, uint8_t *rgb) {
    for (; im; im = im->next) {
        uint32_t r = im->color >> 24, g = im->color >> 16 & 255, b = im->color >> 8 & 255, a = 255 - (im->color & 255);
        for (int y = 0; y < im->h; y++) {
            const uint8_t *cover = im->bitmap + (ptrdiff_t)y * im->stride;
            uint8_t *to = rgb + ((ptrdiff_t)(im->dst_y + y) * w + im->dst_x) * 3;
            for (int x = 0; x < im->w; x++, to += 3) {
                uint32_t k = cover[x] * a / 255;
                if (!k) continue;
                to[0] = mix(to[0], r, k);
                to[1] = mix(to[1], g, k);
                to[2] = mix(to[2], b, k);
            }
        }
    }
}

// Draws a palette picture into the box at `x0`, `y0` of size `bw` by `bh`, averaging the
// pixels that fall together. The box may reach over the edges.
static void draw_picture(const AVSubtitleRect *r, int x0, int y0, int bw, int bh, int w, int h, uint8_t *rgb) {
    const uint32_t *palette = (const uint32_t *)r->data[1]; // ARGB
    for (int y = y0 < 0 ? -y0 : 0; y < bh && y0 + y < h; y++) {
        int sy = (int)((int64_t)y * r->h / bh), ey = (int)((int64_t)(y + 1) * r->h / bh);
        if (ey <= sy) ey = sy + 1;
        for (int x = x0 < 0 ? -x0 : 0; x < bw && x0 + x < w; x++) {
            int sx = (int)((int64_t)x * r->w / bw), ex = (int)((int64_t)(x + 1) * r->w / bw);
            if (ex <= sx) ex = sx + 1;
            uint32_t a = 0, red = 0, green = 0, blue = 0, n = (uint32_t)((ey - sy) * (ex - sx));
            for (int v = sy; v < ey; v++)
                for (int u = sx; u < ex; u++) {
                    uint32_t c = palette[r->data[0][v * r->linesize[0] + u]], k = c >> 24;
                    a += k;
                    red += (c >> 16 & 255) * k;
                    green += (c >> 8 & 255) * k;
                    blue += (c & 255) * k;
                }
            if (!a) continue;
            uint8_t *to = rgb + ((ptrdiff_t)(y0 + y) * w + x0 + x) * 3;
            to[0] = mix(to[0], red / a, a / n);
            to[1] = mix(to[1], green / a, a / n);
            to[2] = mix(to[2], blue / a, a / n);
        }
    }
}

static int within(int at, int size, int room) { return at + size > room ? (room > size ? room - size : 0) : at < 0 ? 0 : at; }

// Draws what is on at `ms` over the packed RGB picture that was made from `fr`.
void bleep_subs_draw(struct bleep_subs *s, const AVFrame *fr, int64_t ms, uint32_t w, uint32_t h, uint8_t *rgb, size_t len) {
    if (len < (size_t)w * h * 3 || !w || !h) return;
    int turned = (fr->width > fr->height) != (w > h);
    int vw = turned ? fr->height : fr->width, vh = turned ? fr->width : fr->height;
    if (s->track) {
        ass_set_frame_size(s->renderer, (int)w, (int)h);
        ass_set_storage_size(s->renderer, vw, vh);
        draw_glyphs(ass_render_frame(s->renderer, s->track, ms, NULL), (int)w, rgb);
        return;
    }
    for (int i = 0; i < s->count; i++) {
        const struct set *t = &s->sets[i];
        if (ms < t->from || ms >= t->to) continue;
        int cw = t->w > 0 ? t->w : vw, ch = t->h > 0 ? t->h : vh;
        // Films are often cropped to less than the screen their subtitles were made for.
        double seen = (double)vh * cw / vw;
        if (seen > ch * 0.98) seen = ch;
        double kx = (double)w / cw, ky = h / seen, up = (ch - seen) / 2;
        for (unsigned k = 0; k < t->sub.num_rects; k++) {
            const AVSubtitleRect *r = t->sub.rects[k];
            if (r->type != SUBTITLE_BITMAP || r->w <= 0 || r->h <= 0) continue;
            int bw = (int)(r->w * kx + 0.5), bh = (int)(r->h * ky + 0.5);
            if (bw < 1 || bh < 1) continue;
            draw_picture(r, within((int)(r->x * kx), bw, (int)w), within((int)((r->y - up) * ky), bh, (int)h), bw, bh, (int)w, (int)h, rgb);
        }
    }
}
