/* test: ICDecompressEx (rectangles) against plain ICDecompress, frame by frame, on IV41 AVIs.
   Five decoder instances read the same stream: A plain, whole frame; B Ex, whole frame into a
   same-size bitmap (what MAGVID.DLL asks for); C Ex, the frame less a border, into a larger bitmap at
   an offset; E as C but scaled to 3/2 the width and 2/3 the height; F as C but hanging off the
   bitmap's bottom-right corner, with guard bytes after the bitmap. B must equal A byte for byte, C's
   and F's visible rectangles the same pixels of A, E's the nearest pixels of A, with the rest of
   their bitmaps (and F's guard) untouched. Also checks that MAGVID.DLL's Wiz Stats query, whose
   destination rectangle is the window's place on the screen, is accepted.
   B, C and D get the input format with biSizeImage left at the value stored in the file, as MAGVID.DLL
   leaves it (some files store less than their largest frame). B's and C's frames are announced with
   iv41_frame_read, as the helper's AVIStreamRead hook does; C's buffer holds older bytes past the frame.
   D's are not announced and its biSizeImage is far too large, with each frame placed at the very end
   of readable memory: it must not crash, and must decode exactly that frame (equal to A).
   Usage: iv4ex FILE.avi... [BITS]   (BITS 16, 24 or 32; default 24) */
#include <windows.h>
#include <vfw.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../iv41vfw.h"

static void logline(const char *s) { (void)s; }

static int stride(int w, int bits) { return ((w * bits + 31) / 32) * 4; }

static int test_file(const char *path, int bits)
{
    PAVIFILE f; PAVISTREAM s; HIC a, b, c, d, e, f2; LONG i, n, bytes, fmtsize = 0;
    BITMAPINFOHEADER *in, *stale, *huge, oa, oc, oe; ICDECOMPRESSEX eb, ec, ed, ee, ef;
    BYTE *src, *ba, *bb, *bc, *bd, *be, *bf, *edge;
    int w, h, sa, sc, se, cx = 8, cy = 6, ox = 5, oy = 7, cw, ch, sw, sh, fx0, fy0, bad = 0, frames = 0, x, y, bpp = bits / 8;
    const int guard = 64 << 10;
    static BYTE buf[4 << 20], bufc[4 << 20];
    if (AVIFileOpenA(&f, path, OF_READ, NULL) || AVIFileGetStream(f, &s, streamtypeVIDEO, 0)) { printf("%s: cannot open\n", path); return 1; }
    AVIStreamReadFormat(s, AVIStreamStart(s), NULL, &fmtsize);
    in = (BITMAPINFOHEADER *)calloc(1, fmtsize + 64);
    AVIStreamReadFormat(s, AVIStreamStart(s), in, &fmtsize);
    stale = (BITMAPINFOHEADER *)calloc(1, fmtsize + 64); memcpy(stale, in, fmtsize);
    if (!stale->biSizeImage) stale->biSizeImage = 3u << 20;    /* no value in the file: any large one */
    huge = (BITMAPINFOHEADER *)calloc(1, fmtsize + 64); memcpy(huge, in, fmtsize); huge->biSizeImage = 3u << 20;
    edge = (BYTE *)VirtualAlloc(NULL, 8u << 20, MEM_RESERVE, PAGE_NOACCESS);   /* 4 MB readable, then none */
    VirtualAlloc(edge, 4u << 20, MEM_COMMIT, PAGE_READWRITE);
    w = in->biWidth; h = abs(in->biHeight); cw = w - 2 * cx; ch = h - 2 * cy;
    memset(&oa, 0, sizeof oa);
    oa.biSize = sizeof oa; oa.biWidth = w; oa.biHeight = h; oa.biPlanes = 1; oa.biBitCount = (WORD)bits; oa.biCompression = BI_RGB;
    sa = stride(w, bits); oa.biSizeImage = sa * h;
    oc = oa; oc.biWidth = w + 20; oc.biHeight = -(h + 30);            /* larger, and top-down */
    sc = stride(oc.biWidth, bits); oc.biSizeImage = sc * (h + 30);
    sw = cw * 3 / 2; sh = ch * 2 / 3;                                  /* E's scaled rectangle */
    oe = oa; oe.biWidth = ox + sw + 10; oe.biHeight = -(oy + sh + 10);
    se = stride(oe.biWidth, bits); oe.biSizeImage = se * (oy + sh + 10);
    a = ICLocate(ICTYPE_VIDEO, 0, in, &oa, ICMODE_DECOMPRESS);
    b = ICLocate(ICTYPE_VIDEO, 0, in, NULL, ICMODE_DECOMPRESS);
    c = ICLocate(ICTYPE_VIDEO, 0, in, NULL, ICMODE_DECOMPRESS);
    d = ICLocate(ICTYPE_VIDEO, 0, in, NULL, ICMODE_DECOMPRESS);
    e = ICLocate(ICTYPE_VIDEO, 0, in, NULL, ICMODE_DECOMPRESS);
    f2 = ICLocate(ICTYPE_VIDEO, 0, in, NULL, ICMODE_DECOMPRESS);
    if (!a || !b || !c || !d || !e || !f2) { printf("%s: no decoder\n", path); return 1; }
    fx0 = (w + 20) - cw / 2; fy0 = (h + 30) - ch / 2;                 /* F: in oc's format, half off each edge */
    bf = (BYTE *)malloc(oc.biSizeImage + guard); memset(bf, 0xAA, oc.biSizeImage + guard);
    ba = (BYTE *)malloc(oa.biSizeImage); bb = (BYTE *)malloc(oa.biSizeImage); bc = (BYTE *)malloc(oc.biSizeImage); bd = (BYTE *)malloc(oa.biSizeImage);
    be = (BYTE *)malloc(oe.biSizeImage);
    memset(ba, 0, oa.biSizeImage); memset(bb, 0x55, oa.biSizeImage); memset(bc, 0xAA, oc.biSizeImage); memset(be, 0xAA, oe.biSizeImage);
    memset(&eb, 0, sizeof eb);
    eb.lpbiSrc = stale; eb.lpbiDst = &oa; eb.lpDst = bb; eb.dxSrc = eb.dxDst = w; eb.dySrc = eb.dyDst = h;
    ec = eb; ec.lpbiDst = &oc; ec.lpDst = bc; ec.xSrc = cx; ec.ySrc = cy; ec.dxSrc = ec.dxDst = cw; ec.dySrc = ec.dyDst = ch;
    ec.xDst = ox; ec.yDst = oy;
    ed = eb; ed.lpbiSrc = huge; ed.lpDst = bd;
    if (ICSendMessage(b, ICM_DECOMPRESSEX_BEGIN, (DWORD_PTR)&eb, sizeof eb) != ICERR_OK ||
        ICSendMessage(c, ICM_DECOMPRESSEX_BEGIN, (DWORD_PTR)&ec, sizeof ec) != ICERR_OK ||
        ICSendMessage(d, ICM_DECOMPRESSEX_BEGIN, (DWORD_PTR)&ed, sizeof ed) != ICERR_OK ||
        ICDecompressBegin(a, in, &oa) != ICERR_OK) { printf("%s: begin refused\n", path); return 1; }
    {   ICDECOMPRESSEX st = eb; st.xDst = 328; st.yDst = 156;     /* MAGVID.DLL's query for Wiz Stats: accepted */
        if (ICSendMessage(b, ICM_DECOMPRESSEX_QUERY, (DWORD_PTR)&st, sizeof st) != ICERR_OK) { printf("%s: MAGVID.DLL's room-animation query refused\n", path); bad++; } }
    ef = ec; ef.lpDst = bf; ef.xDst = fx0; ef.yDst = fy0;         /* F: off the bitmap's bottom-right corner */
    if (ICSendMessage(f2, ICM_DECOMPRESSEX_BEGIN, (DWORD_PTR)&ef, sizeof ef) != ICERR_OK) { printf("%s: off-bitmap begin refused\n", path); return 1; }
    ee = ec; ee.lpbiDst = &oe; ee.lpDst = be; ee.dxDst = sw; ee.dyDst = sh;   /* scaled, into oe at (ox, oy) */
    if (ICSendMessage(e, ICM_DECOMPRESSEX_BEGIN, (DWORD_PTR)&ee, sizeof ee) != ICERR_OK) { printf("%s: scaled begin refused\n", path); return 1; }
    n = AVIStreamLength(s);
    for (i = AVIStreamStart(s); i < AVIStreamStart(s) + n; i++) {
        DWORD fl = AVIStreamIsKeyFrame(s, i) ? 0 : ICDECOMPRESS_NOTKEYFRAME;
        bytes = 0;
        if (AVIStreamRead(s, i, 1, buf, sizeof buf, &bytes, NULL)) continue;
        in->biSizeImage = bytes; src = buf;
        iv41_frame_read(buf, bytes);                              /* B's buffer: size announced */
        memcpy(bufc, buf, bytes); iv41_frame_read(bufc, bytes);   /* C's: announced, older bytes after it */
        memcpy(edge + (4u << 20) - bytes, buf, bytes);            /* D's: not announced, ends at the edge */
        eb.lpSrc = src; ec.lpSrc = ee.lpSrc = ef.lpSrc = bufc; ed.lpSrc = edge + (4u << 20) - bytes;
        eb.dwFlags = ec.dwFlags = ed.dwFlags = ee.dwFlags = ef.dwFlags = fl;
        if (ICDecompress(a, fl, in, src, &oa, ba) != ICERR_OK ||
            ICSendMessage(b, ICM_DECOMPRESSEX, (DWORD_PTR)&eb, sizeof eb) != ICERR_OK ||
            ICSendMessage(c, ICM_DECOMPRESSEX, (DWORD_PTR)&ec, sizeof ec) != ICERR_OK ||
            ICSendMessage(d, ICM_DECOMPRESSEX, (DWORD_PTR)&ed, sizeof ed) != ICERR_OK ||
            ICSendMessage(e, ICM_DECOMPRESSEX, (DWORD_PTR)&ee, sizeof ee) != ICERR_OK ||
            ICSendMessage(f2, ICM_DECOMPRESSEX, (DWORD_PTR)&ef, sizeof ef) != ICERR_OK) { bad++; continue; }
        frames++;
        if (memcmp(ba, bb, oa.biSizeImage)) { if (bad++ < 3) printf("%s: frame %ld: Ex whole frame differs\n", path, i); }
        if (memcmp(ba, bd, oa.biSizeImage)) { if (bad++ < 3) printf("%s: frame %ld: unannounced frame at the edge differs\n", path, i); }
        for (y = 0; y < h + 30; y++)                                   /* oc is top-down; oa bottom-up */
            for (x = 0; x < w + 20; x++) {
                const BYTE *pc = bc + (size_t)y * sc + x * bpp;
                int in_rect = x >= ox && x < ox + cw && y >= oy && y < oy + ch, k;
                if (in_rect) {
                    int fx = x - ox + cx, fy = y - oy + cy;
                    const BYTE *pa = ba + (size_t)(h - 1 - fy) * sa + fx * bpp;
                    if (memcmp(pa, pc, bpp)) { if (bad++ < 3) printf("%s: frame %ld: rectangle pixel %d,%d differs\n", path, i, x, y); goto next; }
                } else
                    for (k = 0; k < bpp; k++)
                        if (pc[k] != 0xAA) { if (bad++ < 3) printf("%s: frame %ld: pixel %d,%d outside the rectangle written\n", path, i, x, y); goto next; }
            }
    next:
        for (y = 0; y < oy + sh + 10; y++)                             /* oe is top-down too */
            for (x = 0; x < ox + sw + 10; x++) {
                const BYTE *pe = be + (size_t)y * se + x * bpp;
                int k;
                if (x >= ox && x < ox + sw && y >= oy && y < oy + sh) {
                    int fx = cx + (x - ox) * cw / sw, fy = cy + (y - oy) * ch / sh;   /* nearest pixel */
                    const BYTE *pa = ba + (size_t)(h - 1 - fy) * sa + fx * bpp;
                    if (memcmp(pa, pe, bpp)) { if (bad++ < 3) printf("%s: frame %ld: scaled pixel %d,%d differs\n", path, i, x, y); goto next2; }
                } else
                    for (k = 0; k < bpp; k++)
                        if (pe[k] != 0xAA) { if (bad++ < 3) printf("%s: frame %ld: pixel %d,%d outside the scaled rectangle written\n", path, i, x, y); goto next2; }
            }
    next2:
        for (y = 0; y < h + 30; y++)                                   /* F: oc's format, top-down */
            for (x = 0; x < w + 20; x++) {
                const BYTE *pf = bf + (size_t)y * sc + x * bpp;
                int k;
                if (x >= fx0 && y >= fy0) {
                    int fx = cx + x - fx0, fy = cy + y - fy0;
                    const BYTE *pa = ba + (size_t)(h - 1 - fy) * sa + fx * bpp;
                    if (memcmp(pa, pf, bpp)) { if (bad++ < 3) printf("%s: frame %ld: off-bitmap rectangle pixel %d,%d differs\n", path, i, x, y); goto next3; }
                } else
                    for (k = 0; k < bpp; k++)
                        if (pf[k] != 0xAA) { if (bad++ < 3) printf("%s: frame %ld: pixel %d,%d outside the off-bitmap rectangle written\n", path, i, x, y); goto next3; }
            }
        for (x = 0; x < guard; x++)
            if (bf[oc.biSizeImage + x] != 0xAA) { if (bad++ < 3) printf("%s: frame %ld: written past the bitmap (byte %d)\n", path, i, x); break; }
    next3:;
    }
    ICSendMessage(f2, ICM_DECOMPRESSEX_END, 0, 0); ICClose(f2);
    ICDecompressEnd(a); ICSendMessage(b, ICM_DECOMPRESSEX_END, 0, 0); ICSendMessage(c, ICM_DECOMPRESSEX_END, 0, 0); ICSendMessage(d, ICM_DECOMPRESSEX_END, 0, 0);
    ICSendMessage(e, ICM_DECOMPRESSEX_END, 0, 0);
    ICClose(a); ICClose(b); ICClose(c); ICClose(d); ICClose(e); VirtualFree(edge, 0, MEM_RELEASE);
    printf("%s: %dx%d, %d frames compared at %d bits: %s\n", path, w, h, frames, bits, bad ? "DIFFERENCES" : "identical");
    AVIStreamRelease(s); AVIFileRelease(f);
    return bad != 0;
}

int main(int argc, char **argv)
{
    int i, bits = 24, last = argc, fails = 0;
    if (argc > 2 && atoi(argv[argc - 1]) > 0) { bits = atoi(argv[argc - 1]); last = argc - 1; }
    iv41_install(logline);
    AVIFileInit();
    for (i = 1; i < last; i++) fails += test_file(argv[i], bits);
    printf("%d of %d files with differences\n", fails, last - 1);
    return fails != 0;
}
