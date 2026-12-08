/* mtg95: Video for Windows driver for Indeo Video Interactive 4 (IV41) over iv4dec.
   Windows 10/11 has no Indeo decoder; ICInstall(ICINSTALL_FUNCTION) makes this one available to
   the process that calls iv41_install (the AVI player MCIAVI, AVIFile, DrawDib all use it), with no
   registry change and no administrator rights.
   Output: RGB 16 (555), 24 or 32 bits, bottom-up or top-down; YUV 4:1:0 with BT.601 studio range,
   chroma interpolated bilinearly. A decoder failure keeps the last good picture. */
#include <windows.h>
#include <vfw.h>
#include <stdlib.h>
#include <stdio.h>
#include "iv4dec.h"
#include "iv41vfw.h"

#define FCC_IV41 mmioFOURCC('I', 'V', '4', '1')
#define FCC_iv41 mmioFOURCC('i', 'v', '4', '1')

typedef struct Inst {
    IV4Dec *dec;
    int failures;
    BYTE *tmp;                       /* ICDecompressEx stretching: the source rectangle, converted */
    size_t tmpsize;
} Inst;

static void (*g_log)(const char *);
static volatile LONG g_logged, g_begins;

static void logmsg(const char *fmt, ...)
{
    char b[300]; va_list ap;
    if (!g_log || InterlockedIncrement(&g_logged) > 40) return;     /* a bad file must not flood the log */
    va_start(ap, fmt); _vsnprintf_s(b, sizeof b, _TRUNCATE, fmt, ap); va_end(ap);
    g_log(b);
}
static void declog(const char *line) { logmsg("IV41 decoder: %s", line); }

static int is_iv41(DWORD c) { return c == FCC_IV41 || c == FCC_iv41; }

static LRESULT query(const BITMAPINFOHEADER *in, const BITMAPINFOHEADER *out)
{
    if (!in || !is_iv41(in->biCompression) || in->biWidth <= 0 || in->biWidth > 4096 ||
        !in->biHeight || abs(in->biHeight) > 4096)
        return ICERR_BADFORMAT;
    if (!out) return ICERR_OK;
    if (out->biCompression != BI_RGB || out->biPlanes != 1 ||
        (out->biBitCount != 16 && out->biBitCount != 24 && out->biBitCount != 32) ||
        out->biWidth != in->biWidth || abs(out->biHeight) != abs(in->biHeight))
        return ICERR_BADFORMAT;
    return ICERR_OK;
}

/* ---------- YUV 4:1:0 to RGB ---------- */
static int clamp255(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }

/* chroma sample i of a 4:1 subsampled line covers pixels 4i..4i+3, centre 4i+1.5: in eighths of a
   chroma sample, pixel p sits at (2p - 3) */
static void chroma_line(const uint8_t *r0, const uint8_t *r1, int fy, int cw, int w, int16_t *out)
{
    int p;
    for (p = 0; p < w; p++) {
        int pos = 2 * p - 3, i0, fx, i1, a, b;
        i0 = pos >> 3; fx = pos & 7;            /* arithmetic shift: floor */
        i1 = i0 + 1;
        if (i0 < 0) i0 = 0;
        if (i1 < 0) i1 = 0;
        if (i0 > cw - 1) i0 = cw - 1;
        if (i1 > cw - 1) i1 = cw - 1;
        a = r0[i0] * (8 - fy) + r1[i0] * fy;
        b = r0[i1] * (8 - fy) + r1[i1] * fy;
        out[p] = (int16_t)(((a * (8 - fx) + b * fx) + 32) >> 6);
    }
}

/* converts the w x h block at (sx, sy) of the picture to (dx, dy) of the bitmap bo/dst (top-left
   origin in both; the caller keeps both rectangles inside). cu and cv hold pic->width + 8 values */
static void convert_rect(const IV4Picture *pic, const BITMAPINFOHEADER *bo, BYTE *dst, int sx, int sy, int dx, int dy,
                         int w, int h, int16_t *cu, int16_t *cv)
{
    int cw = (pic->width + 3) >> 2, ch = (pic->height + 3) >> 2;
    int bpp = bo->biBitCount, stride = ((bo->biWidth * bpp + 31) / 32) * 4, row;
    for (row = 0; row < h; row++) {
        int y = sy + row, pos = 2 * y - 3, j0 = pos >> 3, fy = pos & 7, j1 = j0 + 1, x, drow = dy + row;
        const uint8_t *ys = pic->y + y * pic->ystride;
        BYTE *d = dst + (size_t)(bo->biHeight > 0 ? abs(bo->biHeight) - 1 - drow : drow) * stride + (size_t)dx * (bpp / 8);
        if (j0 < 0) j0 = 0;
        if (j1 < 0) j1 = 0;
        if (j0 > ch - 1) j0 = ch - 1;
        if (j1 > ch - 1) j1 = ch - 1;
        chroma_line(pic->u + j0 * pic->cstride, pic->u + j1 * pic->cstride, fy, cw, sx + w, cu);
        chroma_line(pic->v + j0 * pic->cstride, pic->v + j1 * pic->cstride, fy, cw, sx + w, cv);
        for (x = sx; x < sx + w; x++) {
            int c = 298 * (ys[x] - 16), u = cu[x] - 128, v = cv[x] - 128;
            int r = clamp255((c + 409 * v + 128) >> 8);
            int g = clamp255((c - 100 * u - 208 * v + 128) >> 8);
            int b = clamp255((c + 516 * u + 128) >> 8);
            if (bpp == 32) { d[0] = (BYTE)b; d[1] = (BYTE)g; d[2] = (BYTE)r; d[3] = 0; d += 4; }
            else if (bpp == 24) { d[0] = (BYTE)b; d[1] = (BYTE)g; d[2] = (BYTE)r; d += 3; }
            else { WORD px = (WORD)(((r >> 3) << 10) | ((g >> 3) << 5) | (b >> 3)); memcpy(d, &px, 2); d += 2; }
        }
    }
}

static void convert(const IV4Picture *pic, const BITMAPINFOHEADER *bo, BYTE *dst, int16_t *cu, int16_t *cv)
{
    convert_rect(pic, bo, dst, 0, 0, 0, 0, min(pic->width, bo->biWidth), min(pic->height, abs(bo->biHeight)), cu, cv);
}

/* ---------- decompression ---------- */
static int safe_decode(Inst *in, const void *data, int size, int *got)
{
    int r;
    __try {
        r = iv4_decode(in->dec, data, size, got);
    } __except (GetExceptionCode() == IV4_EXCEPTION || GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION
                ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        logmsg("IV41 decoder: exception %08lx on a %d byte frame; starting over at the next key frame",
               GetExceptionCode(), size);
        iv4_close(in->dec);          /* its state is unknown: a fresh decoder waits for the next intra frame */
        in->dec = iv4_open();
        *got = 0;
        r = -1;
    }
    return r;
}

/* ---------- the input frame's size ----------
   A frame's size is the input format's biSizeImage. Players that call ICDecompress set it for each
   frame, and the plain path keeps to it. MAGVID.DLL calls ICDecompressEx and leaves it at the value
   stored in the file, which is no frame's size: MTGEND.AVI stores 440,640 bytes, so reading that much
   ran past its buffer (an access violation on every frame, and a black picture); BLAK-HIT.AVI stores
   5,870 and has frames of up to 23,170, which reading only that much would cut short. The 1997 codec
   went by the bitstream alone. So for ICDecompressEx the size is the one read: the helper's
   AVIStreamRead hook records each read's buffer and byte count (0 for an empty frame). Without a
   record it is biSizeImage. Either way nothing is read past the end of readable memory. */
static struct { const void *buf; long bytes; } g_reads[8];
static SRWLOCK g_readlock = SRWLOCK_INIT;
static unsigned g_readnext;

void iv41_frame_read(const void *buf, long bytes)
{
    unsigned i;
    if (!buf || bytes < 0) return;
    AcquireSRWLockExclusive(&g_readlock);
    for (i = 0; i < 8 && g_reads[i].buf != buf; i++) ;
    if (i == 8) i = g_readnext++ % 8;                   /* a new buffer takes the oldest slot */
    g_reads[i].buf = buf; g_reads[i].bytes = bytes;
    ReleaseSRWLockExclusive(&g_readlock);
}

static long frame_read_size(const void *buf)           /* -1: no read recorded into buf */
{
    long r = -1; unsigned i;
    AcquireSRWLockShared(&g_readlock);
    for (i = 0; i < 8; i++) if (g_reads[i].buf == buf) r = g_reads[i].bytes;
    ReleaseSRWLockShared(&g_readlock);
    return r;
}

/* how many of the `want` bytes at p can be read, following committed readable pages */
static int readable(const void *p, int want)
{
    const BYTE *a = (const BYTE *)p, *end = a + want;
    MEMORY_BASIC_INFORMATION mi;
    while (a < end && VirtualQuery(a, &mi, sizeof mi) == sizeof mi && mi.State == MEM_COMMIT &&
           !(mi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) && (mi.Protect & 0xFF) != 0)
        a = (const BYTE *)mi.BaseAddress + mi.RegionSize;
    return a >= end ? want : (int)(a - (const BYTE *)p);
}

static int frame_size(const BITMAPINFOHEADER *bi, const void *data, BOOL use_read)
{
    long size = bi->biSizeImage, known = use_read ? frame_read_size(data) : -1;
    if (known >= 0) size = known;
    return size > 0 ? readable(data, (int)size) : 0;
}

/* decodes one frame; returns the picture to show, or NULL (nothing yet, or HURRYUP: decoded for the
   next frames but not shown). use_read: the frame's size is the one recorded by iv41_frame_read */
static const IV4Picture *decode_frame(Inst *in, const BITMAPINFOHEADER *bi, const void *data, DWORD flags, BOOL use_read,
                                      IV4Picture *pic)
{
    int got = 0, size = data ? frame_size(bi, data, use_read) : 0;
    if (size > 0 && !(flags & ICDECOMPRESS_NULLFRAME)) {
        int r = safe_decode(in, data, size, &got);
        if (r < 0 && ++in->failures <= 5) logmsg("IV41 decoder: frame of %d bytes not decoded (%d)", size, r);
    }
    if (flags & ICDECOMPRESS_HURRYUP) return NULL;
    return in->dec && iv4_picture(in->dec, pic) ? pic : NULL;
}

static LRESULT decompress(Inst *in, const ICDECOMPRESS *icd)
{
    IV4Picture pic;
    int16_t *cu, *cv;
    if (!icd || !icd->lpbiInput || !icd->lpbiOutput || !icd->lpOutput) return ICERR_BADPARAM;
    if (query(icd->lpbiInput, icd->lpbiOutput) != ICERR_OK) return ICERR_BADFORMAT;
    if (!in->dec && !(in->dec = iv4_open())) return ICERR_MEMORY;
    if (!decode_frame(in, icd->lpbiInput, icd->lpInput, icd->dwFlags, FALSE, &pic)) return ICERR_OK;  /* leave the buffer */
    cu = (int16_t *)_alloca(2 * sizeof(int16_t) * (pic.width + 8));
    cv = cu + pic.width + 8;
    convert(&pic, icd->lpbiOutput, icd->lpOutput, cu, cv);
    return ICERR_OK;
}

/* ---------- ICDecompressEx: source and destination rectangles ----------
   Used by MAGVID.DLL (World's ending movie and Wiz Stats' animations, through statwin.dll), which
   asks for every frame into a 24-bit bitmap (MAGVID.DLL 0x1000426d sets that unconditionally). The
   query and begin check only the formats: for Wiz Stats' room animations MAGVID.DLL's query gives the
   window's place on the screen as the destination rectangle (328,156 368x432 into a 368x432 bitmap),
   while its decode calls give 0,0. Refusing that query meant no picture at all, and the 1997 codec
   accepted it. Each decode maps the source rectangle onto the destination rectangle, copied as is or
   scaled by nearest pixel, and writes only the part inside the destination bitmap, from the part of
   the source inside the frame. A zero-size rectangle means the whole frame, or the source's size. */
static LRESULT query_ex(const ICDECOMPRESSEX *e)
{
    const BITMAPINFOHEADER *d;
    if (!e || !e->lpbiSrc || query(e->lpbiSrc, NULL) != ICERR_OK) return ICERR_BADFORMAT;
    if (!(d = e->lpbiDst)) return ICERR_OK;
    if (d->biCompression != BI_RGB || d->biPlanes != 1 ||
        (d->biBitCount != 16 && d->biBitCount != 24 && d->biBitCount != 32) || d->biWidth <= 0 || !d->biHeight)
        return ICERR_BADFORMAT;
    return ICERR_OK;
}

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

static LRESULT decompress_ex(Inst *in, const ICDECOMPRESSEX *e)
{
    IV4Picture pic;
    const BITMAPINFOHEADER *bo;
    int16_t *cu, *cv;
    int xs, ys, ws, hs, xd, yd, wd, hd, bw, bh;
    if (!e || !e->lpbiSrc || !e->lpbiDst || !e->lpDst) return ICERR_BADPARAM;
    if (query_ex(e) != ICERR_OK) return ICERR_BADFORMAT;
    if (!in->dec && !(in->dec = iv4_open())) return ICERR_MEMORY;
    if (!decode_frame(in, e->lpbiSrc, e->lpSrc, e->dwFlags, TRUE, &pic)) return ICERR_OK;  /* leave the buffer */
    bo = e->lpbiDst; bw = bo->biWidth; bh = abs(bo->biHeight);
    xs = e->xSrc; ys = e->ySrc; ws = e->dxSrc; hs = e->dySrc;
    if (ws <= 0 || hs <= 0) { xs = ys = 0; ws = pic.width; hs = pic.height; }
    xd = e->xDst; yd = e->yDst; wd = e->dxDst; hd = e->dyDst;
    if (wd <= 0 || hd <= 0) { wd = ws; hd = hs; }
    cu = (int16_t *)_alloca(2 * sizeof(int16_t) * (pic.width + 8));
    cv = cu + pic.width + 8;
    if (wd == ws && hd == hs) {                                  /* as is: where both rectangles are inside */
        int x0 = max(0, max(-xs, -xd)), y0 = max(0, max(-ys, -yd));
        int x1 = min(ws, min(pic.width - xs, bw - xd)), y1 = min(hs, min(pic.height - ys, bh - yd));
        if (x1 > x0 && y1 > y0)
            convert_rect(&pic, bo, e->lpDst, xs + x0, ys + y0, xd + x0, yd + y0, x1 - x0, y1 - y0, cu, cv);
    } else {                                                     /* scaled: convert the source part, then sample */
        BITMAPINFOHEADER tb;
        int sx0 = clampi(xs, 0, pic.width), sx1 = clampi(xs + ws, 0, pic.width);
        int sy0 = clampi(ys, 0, pic.height), sy1 = clampi(ys + hs, 0, pic.height);
        int tw = sx1 - sx0, th = sy1 - sy0, bpp = bo->biBitCount / 8, x, y;
        int stride = ((bw * bo->biBitCount + 31) / 32) * 4, ts = ((tw * bo->biBitCount + 31) / 32) * 4;
        int dx0 = max(0, xd), dx1 = min(bw, xd + wd), dy0 = max(0, yd), dy1 = min(bh, yd + hd);
        size_t need = (size_t)ts * (th > 0 ? th : 0);
        if (tw <= 0 || th <= 0 || dx1 <= dx0 || dy1 <= dy0) return ICERR_OK;
        if (need > in->tmpsize) {
            BYTE *t = (BYTE *)realloc(in->tmp, need);
            if (!t) return ICERR_MEMORY;
            in->tmp = t; in->tmpsize = need;
        }
        memset(&tb, 0, sizeof tb);
        tb.biSize = sizeof tb; tb.biWidth = tw; tb.biHeight = -th; tb.biPlanes = 1; tb.biBitCount = bo->biBitCount;
        convert_rect(&pic, &tb, in->tmp, sx0, sy0, 0, 0, tw, th, cu, cv);
        for (y = dy0; y < dy1; y++) {
            int sy = ys + (int)((long long)(y - yd) * hs / hd);
            BYTE *d;
            if (sy < sy0 || sy >= sy1) continue;
            d = (BYTE *)e->lpDst + (size_t)(bo->biHeight > 0 ? bh - 1 - y : y) * stride;
            for (x = dx0; x < dx1; x++) {
                int sx = xs + (int)((long long)(x - xd) * ws / wd);
                if (sx >= sx0 && sx < sx1)
                    memcpy(d + (size_t)x * bpp, in->tmp + (size_t)(sy - sy0) * ts + (size_t)(sx - sx0) * bpp, bpp);
            }
        }
    }
    return ICERR_OK;
}

static LRESULT CALLBACK iv41_proc(DWORD_PTR id, HDRVR hdrvr, UINT msg, LPARAM l1, LPARAM l2)
{
    Inst *in = (Inst *)id;
    switch (msg) {
    case DRV_LOAD: case DRV_FREE: case DRV_ENABLE: case DRV_DISABLE:
        return 1;
    case DRV_OPEN: {
        ICOPEN *io = (ICOPEN *)l2;
        if (io && io->fccType != ICTYPE_VIDEO && io->fccType != streamtypeVIDEO) return 0;
        if (io && (io->dwFlags & (ICMODE_COMPRESS | ICMODE_FASTCOMPRESS))) { io->dwError = ICERR_UNSUPPORTED; return 0; }
        in = (Inst *)calloc(1, sizeof *in);
        if (io) io->dwError = in ? ICERR_OK : ICERR_MEMORY;
        return (LRESULT)in;
    }
    case DRV_CLOSE:
        if (in) { iv4_close(in->dec); free(in->tmp); free(in); }
        return 1;
    case DRV_QUERYCONFIGURE:
        return 0;
    case ICM_GETSTATE: case ICM_SETSTATE:
        return 0;
    case ICM_GETINFO: {
        ICINFO *ii = (ICINFO *)l1;
        if (!ii || (DWORD)l2 < sizeof(ICINFO)) return 0;
        memset(ii, 0, sizeof *ii);
        ii->dwSize = sizeof *ii;
        ii->fccType = ICTYPE_VIDEO;
        ii->fccHandler = FCC_IV41;
        ii->dwVersion = 1;
        ii->dwVersionICM = ICVERSION;
        lstrcpynW(ii->szName, L"IV41", 16);
        lstrcpynW(ii->szDescription, L"Indeo Video Interactive 4 (mtg95, FFmpeg decoder)", 128);
        return sizeof *ii;
    }
    case ICM_DECOMPRESS_QUERY:
        return query((const BITMAPINFOHEADER *)l1, (const BITMAPINFOHEADER *)l2);
    case ICM_DECOMPRESS_GET_FORMAT: {
        const BITMAPINFOHEADER *bi = (const BITMAPINFOHEADER *)l1;
        BITMAPINFOHEADER *bo = (BITMAPINFOHEADER *)l2;
        if (query(bi, NULL) != ICERR_OK) return ICERR_BADFORMAT;
        if (!bo) return sizeof(BITMAPINFOHEADER);
        memset(bo, 0, sizeof *bo);
        bo->biSize = sizeof *bo;
        bo->biWidth = bi->biWidth;
        bo->biHeight = abs(bi->biHeight);
        bo->biPlanes = 1;
        bo->biBitCount = 24;
        bo->biCompression = BI_RGB;
        bo->biSizeImage = ((bo->biWidth * 24 + 31) / 32) * 4 * bo->biHeight;
        return ICERR_OK;
    }
    case ICM_DECOMPRESS_GET_PALETTE:
        return ICERR_BADFORMAT;
    case ICM_DECOMPRESS_BEGIN: {
        LRESULT r = query((const BITMAPINFOHEADER *)l1, (const BITMAPINFOHEADER *)l2);
        if (r != ICERR_OK) return r;
        if (!in) return ICERR_BADHANDLE;
        if (!in->dec && !(in->dec = iv4_open())) return ICERR_MEMORY;
        if (l2 && InterlockedIncrement(&g_begins) <= 12)
            logmsg("IV41 decoder: playing %ldx%ld video as %d-bit RGB", ((const BITMAPINFOHEADER *)l1)->biWidth,
                   labs(((const BITMAPINFOHEADER *)l1)->biHeight), ((const BITMAPINFOHEADER *)l2)->biBitCount);
        return ICERR_OK;
    }
    case ICM_DECOMPRESS:
        return in ? decompress(in, (const ICDECOMPRESS *)l1) : ICERR_BADHANDLE;
    case ICM_DECOMPRESS_END:
        return ICERR_OK;
    case ICM_DECOMPRESSEX_QUERY:
        return query_ex((const ICDECOMPRESSEX *)l1);
    case ICM_DECOMPRESSEX_BEGIN: {
        const ICDECOMPRESSEX *e = (const ICDECOMPRESSEX *)l1;
        LRESULT r = query_ex(e);
        if (r != ICERR_OK) return r;
        if (!in) return ICERR_BADHANDLE;
        if (!in->dec && !(in->dec = iv4_open())) return ICERR_MEMORY;
        if (e->lpbiDst && InterlockedIncrement(&g_begins) <= 12)
            logmsg("IV41 decoder: playing %ldx%ld video as %d-bit RGB (rectangles)", e->lpbiSrc->biWidth,
                   labs(e->lpbiSrc->biHeight), e->lpbiDst->biBitCount);
        return ICERR_OK;
    }
    case ICM_DECOMPRESSEX:
        return in ? decompress_ex(in, (const ICDECOMPRESSEX *)l1) : ICERR_BADHANDLE;
    case ICM_DECOMPRESSEX_END:
        return ICERR_OK;
    }
    (void)hdrvr;
    if (msg < DRV_USER) return 0;                 /* other driver messages: nothing to do */
    return ICERR_UNSUPPORTED;
}

int iv41_install(void (*log)(const char *line))
{
    int n = 0;
    g_log = log;
    iv4_set_log(declog);
    if (ICInstall(ICTYPE_VIDEO, FCC_IV41, (LPARAM)iv41_proc, NULL, ICINSTALL_FUNCTION)) n++;
    if (ICInstall(ICTYPE_VIDEO, FCC_iv41, (LPARAM)iv41_proc, NULL, ICINSTALL_FUNCTION)) n++;
    return n;
}
