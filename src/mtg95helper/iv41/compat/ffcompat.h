/* mtg95: the small part of FFmpeg's libavutil/libavcodec API that FFmpeg's Indeo 4 decoder
   (ivi.c, ivi_dsp.c, indeo4.c, unchanged) uses, so those files build on their own with MSVC.
   Little-endian bit reader only; VLC tables are flat (every Indeo code is <= 13 bits). */
#ifndef MTG95_FFCOMPAT_H
#define MTG95_FFCOMPAT_H
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <limits.h>
#include <errno.h>
#include <inttypes.h>

#define av_cold
#define av_unused
#define av_always_inline __forceinline
#define FF_ARRAY_ELEMS(a) (sizeof(a) / sizeof((a)[0]))
#define FFMIN(a, b) ((a) > (b) ? (b) : (a))
#define FFMAX(a, b) ((a) > (b) ? (a) : (b))
#define FFSWAP(type, a, b) do { type SWAP_tmp = b; b = a; a = SWAP_tmp; } while (0)
#define FFALIGN(x, a) (((x) + (a) - 1) & ~((a) - 1))
#define FFSIGN(a) ((a) > 0 ? 1 : -1)

static __inline uint8_t av_clip_uint8(int a) { return (a & ~0xFF) ? (uint8_t)((~a) >> 31) : (uint8_t)a; }
static __inline int av_clip(int a, int amin, int amax) { return a < amin ? amin : a > amax ? amax : a; }
static __inline unsigned av_clip_uintp2(int a, int p)
{ return (a & ~((1 << p) - 1)) ? ((~a) >> 31) & ((1 << p) - 1) : (unsigned)a; }

#define AVERROR(e) (-(e))
#define FFERRTAG(a, b, c, d) (-(int)((unsigned)(a) | ((unsigned)(b) << 8) | ((unsigned)(c) << 16) | ((unsigned)(d) << 24)))
#define AVERROR_INVALIDDATA  FFERRTAG('I', 'N', 'D', 'A')
#define AVERROR_PATCHWELCOME FFERRTAG('P', 'A', 'W', 'E')

#define AV_LOG_ERROR   16
#define AV_LOG_WARNING 24
#define AV_LOG_INFO    32
#define AV_LOG_DEBUG   48
void av_log(void *avcl, int level, const char *fmt, ...);
void avpriv_request_sample(void *avc, const char *msg, ...);
void avpriv_report_missing_feature(void *avc, const char *msg, ...);
#define ff_dlog(ctx, ...) do { } while (0)
void ff_assert_failed(const char *expr, const char *file, int line);   /* raises an exception */
#define av_assert0(cond) do { if (!(cond)) ff_assert_failed(#cond, __FILE__, __LINE__); } while (0)

void *av_malloc(size_t size);
void *av_mallocz(size_t size);
void *av_calloc(size_t nmemb, size_t size);
void  av_free(void *ptr);
void  av_freep(void *ptr);

typedef struct AVOnce { volatile long state; } AVOnce;
#define AV_ONCE_INIT { 0 }
int ff_thread_once(AVOnce *once, void (*fn)(void));

enum AVPixelFormat { AV_PIX_FMT_NONE = -1, AV_PIX_FMT_YUV410P = 6 };
enum AVCodecID     { AV_CODEC_ID_NONE, AV_CODEC_ID_INDEO4, AV_CODEC_ID_INDEO5 };
enum AVMediaType   { AVMEDIA_TYPE_VIDEO };
#define AV_CODEC_CAP_DR1 (1 << 1)

typedef struct AVCodecContext {
    void *priv_data;
    enum AVCodecID codec_id;
    int width, height;
    enum AVPixelFormat pix_fmt;
    int64_t max_pixels;
} AVCodecContext;

typedef struct AVFrame {
    uint8_t *data[4];
    int linesize[4];
    int width, height;
    uint8_t *mem;                  /* one allocation holding all planes */
} AVFrame;

typedef struct AVPacket { uint8_t *data; int size; } AVPacket;

AVFrame *av_frame_alloc(void);
void av_frame_free(AVFrame **frame);
void av_frame_unref(AVFrame *frame);
void av_frame_move_ref(AVFrame *dst, AVFrame *src);
int  ff_get_buffer(AVCodecContext *avctx, AVFrame *frame, int flags);
int  ff_set_dimensions(AVCodecContext *avctx, int width, int height);
int  av_image_check_size2(unsigned w, unsigned h, int64_t max_pixels, enum AVPixelFormat fmt, int log_offset, void *log_ctx);

extern const uint8_t ff_zigzag_direct[64];

/* codec registration, only so indeo4.c's FFCodec definition compiles; the wrapper calls through it */
typedef struct AVCodec { const char *name, *long_name; enum AVMediaType type; enum AVCodecID id; int capabilities; } AVCodec;
typedef struct FFCodec {
    AVCodec p;
    int priv_data_size;
    int (*init)(AVCodecContext *);
    int (*close)(AVCodecContext *);
    int cb_type;
    struct { int (*decode)(AVCodecContext *, AVFrame *, int *, AVPacket *); } cb;
    int caps_internal;
} FFCodec;
#define CODEC_LONG_NAME(str) .p.long_name = str
#define FF_CODEC_CB_TYPE_DECODE 1
#define FF_CODEC_DECODE_CB(func) .cb_type = FF_CODEC_CB_TYPE_DECODE, .cb.decode = (func)
#define FF_CODEC_CAP_INIT_CLEANUP (1 << 1)
#endif
