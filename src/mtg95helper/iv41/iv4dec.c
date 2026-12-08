/* mtg95: what FFmpeg's Indeo 4 decoder needs from libavutil/libavcodec, and the iv4dec.h interface.
   Build with /I compat. */
#include <windows.h>
#include <malloc.h>
#include <stdarg.h>
#include <stdio.h>
#define BITSTREAM_READER_LE
#include "get_bits.h"
#include "iv4dec.h"

extern const FFCodec ff_indeo4_decoder;
static void (*g_logfn)(const char *);

void iv4_set_log(void (*fn)(const char *line)) { g_logfn = fn; }

static void vlog(int level, const char *fmt, va_list ap)
{
    char b[256];
    size_t n;
    if (!g_logfn || level > AV_LOG_WARNING) return;
    _vsnprintf_s(b, sizeof b, _TRUNCATE, fmt, ap);
    n = strlen(b);
    while (n && (b[n - 1] == '\n' || b[n - 1] == '\r')) b[--n] = 0;
    g_logfn(b);
}
void av_log(void *avcl, int level, const char *fmt, ...)
{ va_list ap; (void)avcl; va_start(ap, fmt); vlog(level, fmt, ap); va_end(ap); }
void avpriv_request_sample(void *avc, const char *msg, ...)
{ va_list ap; (void)avc; va_start(ap, msg); vlog(AV_LOG_ERROR, msg, ap); va_end(ap); }
void avpriv_report_missing_feature(void *avc, const char *msg, ...)
{ va_list ap; (void)avc; va_start(ap, msg); vlog(AV_LOG_ERROR, msg, ap); va_end(ap); }

void ff_assert_failed(const char *expr, const char *file, int line)
{
    av_log(NULL, AV_LOG_ERROR, "check failed: %s (%s:%d)", expr, file, line);
    RaiseException(IV4_EXCEPTION, 0, 0, NULL);
}

void *av_malloc(size_t size) { return size > INT_MAX ? NULL : _aligned_malloc(size ? size : 1, 64); }
void *av_mallocz(size_t size) { void *p = av_malloc(size); if (p) memset(p, 0, size); return p; }
void *av_calloc(size_t n, size_t size) { return size && n > INT_MAX / size ? NULL : av_mallocz(n * size); }
void  av_free(void *p) { _aligned_free(p); }
void  av_freep(void *arg) { void *p; memcpy(&p, arg, sizeof p); memset(arg, 0, sizeof p); av_free(p); }

int ff_thread_once(AVOnce *once, void (*fn)(void))
{
    if (InterlockedCompareExchange(&once->state, 1, 0) == 0) {
        fn();
        InterlockedExchange(&once->state, 2);
    } else {
        while (once->state != 2) Sleep(0);
    }
    return 0;
}

const uint8_t ff_zigzag_direct[64] = {
     0,  1,  8, 16,  9,  2,  3, 10, 17, 24, 32, 25, 18, 11,  4,  5,
    12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13,  6,  7, 14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
    58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63,
};

int av_image_check_size2(unsigned w, unsigned h, int64_t max_pixels, enum AVPixelFormat fmt, int lo, void *lc)
{
    (void)fmt; (void)lo; (void)lc;
    if (!w || !h || w > 8192 || h > 8192 || (int64_t)w * h > max_pixels) return AVERROR(EINVAL);
    return 0;
}

AVFrame *av_frame_alloc(void) { return av_mallocz(sizeof(AVFrame)); }
void av_frame_unref(AVFrame *f) { if (f) { av_free(f->mem); memset(f, 0, sizeof *f); } }
void av_frame_free(AVFrame **f) { if (f && *f) { av_frame_unref(*f); av_freep(f); } }
void av_frame_move_ref(AVFrame *dst, AVFrame *src) { av_frame_unref(dst); *dst = *src; memset(src, 0, sizeof *src); }

int ff_set_dimensions(AVCodecContext *avctx, int w, int h)
{
    if (av_image_check_size2(w, h, avctx->max_pixels, AV_PIX_FMT_YUV410P, 0, avctx) < 0) return AVERROR(EINVAL);
    avctx->width = w; avctx->height = h;
    return 0;
}

/* YUV 4:1:0 planes with room to spare on every side */
int ff_get_buffer(AVCodecContext *avctx, AVFrame *f, int flags)
{
    int w = avctx->width, h = avctx->height;
    int ys = FFALIGN(w + 32, 64), cw = (w + 3) >> 2, ch = (h + 3) >> 2, cs = FFALIGN(cw + 32, 64);
    size_t ysz = (size_t)ys * (h + 8), csz = (size_t)cs * (ch + 8);
    (void)flags;
    av_frame_unref(f);
    if (!(f->mem = av_mallocz(ysz + 2 * csz))) return AVERROR(ENOMEM);
    f->data[0] = f->mem;              f->linesize[0] = ys;
    f->data[1] = f->mem + ysz;        f->linesize[1] = cs;
    f->data[2] = f->mem + ysz + csz;  f->linesize[2] = cs;
    f->width = w; f->height = h;
    return 0;
}

int ff_vlc_init_sparse(VLC *vlc, int nb_bits, int nb_codes, const void *bits, int bits_wrap, int bits_size,
                       const void *codes, int codes_wrap, int codes_size,
                       const void *symbols, int symbols_wrap, int symbols_size, int flags)
{
    int size = 1 << nb_bits, i;
#define GET(v, tab, i, wrap, sz) do { const uint8_t *p_ = (const uint8_t *)(tab) + (i) * (wrap); \
        v = (sz) == 1 ? *p_ : (sz) == 2 ? *(const uint16_t *)p_ : *(const uint32_t *)p_; } while (0)
    if (nb_bits < 1 || nb_bits > 16 || !(flags & VLC_INIT_OUTPUT_LE)) return AVERROR(EINVAL);
    if (flags & VLC_INIT_USE_STATIC) {
        if (!vlc->table || vlc->table_allocated < size) return AVERROR(EINVAL);
    } else {
        if (!(vlc->table = av_malloc(size * sizeof(VLCElem)))) return AVERROR(ENOMEM);
        vlc->table_allocated = size;
    }
    vlc->bits = nb_bits; vlc->table_size = size;
    for (i = 0; i < size; i++) { vlc->table[i].sym = -1; vlc->table[i].len = 0; }
    for (i = 0; i < nb_codes; i++) {
        unsigned len, code, sym, rev, k, h;
        GET(len, bits, i, bits_wrap, bits_size);
        if (!len) continue;
        GET(code, codes, i, codes_wrap, codes_size);
        if (symbols) GET(sym, symbols, i, symbols_wrap, symbols_size); else sym = i;
        if (len > (unsigned)nb_bits || code >= (1u << len)) goto fail;
        if (flags & VLC_INIT_INPUT_LE) rev = code;
        else for (rev = 0, k = 0; k < len; k++) rev |= ((code >> (len - 1 - k)) & 1) << k;   /* first bit read = MSB */
        for (h = 0; h < (1u << (nb_bits - len)); h++) {
            VLCElem *e = &vlc->table[rev | (h << len)];
            if (e->len) goto fail;                                   /* not a prefix code */
            e->sym = (VLCBaseType)sym; e->len = (VLCBaseType)len;
        }
    }
    return 0;
fail:
    if (!(flags & VLC_INIT_USE_STATIC)) { av_freep(&vlc->table); vlc->table_allocated = 0; }
    return AVERROR_INVALIDDATA;
#undef GET
}
void ff_vlc_free(VLC *vlc) { av_freep(&vlc->table); vlc->table_allocated = vlc->table_size = 0; }

/* ---------- iv4dec.h ---------- */
struct IV4Dec {
    AVCodecContext ctx;
    AVFrame *work, *pic;
    uint8_t *buf;
    int bufsize;
};

IV4Dec *iv4_open(void)
{
    IV4Dec *d = av_mallocz(sizeof *d);
    if (!d) return NULL;
    d->ctx.codec_id = AV_CODEC_ID_INDEO4;
    d->ctx.max_pixels = INT_MAX;
    d->ctx.priv_data = av_mallocz(ff_indeo4_decoder.priv_data_size);
    d->work = av_frame_alloc();
    d->pic = av_frame_alloc();
    if (!d->ctx.priv_data || !d->work || !d->pic || ff_indeo4_decoder.init(&d->ctx) < 0) {
        iv4_close(d);
        return NULL;
    }
    return d;
}

void iv4_close(IV4Dec *d)
{
    if (!d) return;
    if (d->ctx.priv_data) { ff_indeo4_decoder.close(&d->ctx); av_freep(&d->ctx.priv_data); }
    av_frame_free(&d->work);
    av_frame_free(&d->pic);
    av_freep(&d->buf);
    av_free(d);
}

int iv4_decode(IV4Dec *d, const void *data, int size, int *got)
{
    AVPacket pkt;
    int r, g = 0;
    *got = 0;
    if (size <= 0) return 0;
    if (size > d->bufsize) {                     /* a copy with zero padding after it, for the bit reader */
        av_freep(&d->buf);
        if (!(d->buf = av_malloc(size + 64))) { d->bufsize = 0; return AVERROR(ENOMEM); }
        d->bufsize = size;
    }
    memcpy(d->buf, data, size);
    memset(d->buf + size, 0, 64);
    pkt.data = d->buf; pkt.size = size;
    r = ff_indeo4_decoder.cb.decode(&d->ctx, d->work, &g, &pkt);
    if (r >= 0 && g) {
        av_frame_move_ref(d->pic, d->work);
        *got = 1;
    }
    return r < 0 ? r : 0;
}

int iv4_picture(IV4Dec *d, IV4Picture *p)
{
    if (!d->pic->mem) return 0;
    p->y = d->pic->data[0]; p->u = d->pic->data[1]; p->v = d->pic->data[2];
    p->ystride = d->pic->linesize[0]; p->cstride = d->pic->linesize[1];
    p->width = d->pic->width; p->height = d->pic->height;
    return 1;
}
