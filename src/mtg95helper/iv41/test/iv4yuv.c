/* test: decode an AVI's IV41 video with iv4dec and write raw yuv410p frames (to compare with
   ffmpeg -i X.avi -fps_mode passthrough -f rawvideo -pix_fmt yuv410p). Usage: iv4yuv IN.avi OUT.yuv */
#include <windows.h>
#include <vfw.h>
#include <stdio.h>
#include <io.h>
#include <fcntl.h>
#include "../iv4dec.h"

static void logline(const char *s) { fprintf(stderr, "decoder: %s\n", s); }

int main(int argc, char **argv)
{
    PAVIFILE f; PAVISTREAM s; AVISTREAMINFOA si; IV4Dec *d; FILE *o; LONG i, n, bytes; int got, frames = 0, errors = 0;
    static BYTE buf[4 << 20];
    if (argc < 3) return 2;
    AVIFileInit();
    if (AVIFileOpenA(&f, argv[1], OF_READ, NULL)) { fprintf(stderr, "cannot open\n"); return 1; }
    if (AVIFileGetStream(f, &s, streamtypeVIDEO, 0)) { fprintf(stderr, "no video\n"); return 1; }
    AVIStreamInfoA(s, &si, sizeof si);
    n = AVIStreamLength(s);
    d = iv4_open(); iv4_set_log(logline);
    if (!strcmp(argv[2], "-")) { _setmode(_fileno(stdout), _O_BINARY); o = stdout; } else o = fopen(argv[2], "wb");
    for (i = AVIStreamStart(s); i < AVIStreamStart(s) + n; i++) {
        IV4Picture p; int y;
        bytes = 0;
        if (AVIStreamRead(s, i, 1, buf, sizeof buf, &bytes, NULL)) { errors++; continue; }
        __try { if (iv4_decode(d, buf, bytes, &got) < 0) errors++; }
        __except (GetExceptionCode() == IV4_EXCEPTION) { errors++; got = 0; }
        if (!got || !iv4_picture(d, &p)) continue;
        for (y = 0; y < p.height; y++) fwrite(p.y + y * p.ystride, 1, p.width, o);
        for (y = 0; y < (p.height + 3) / 4; y++) fwrite(p.u + y * p.cstride, 1, (p.width + 3) / 4, o);
        for (y = 0; y < (p.height + 3) / 4; y++) fwrite(p.v + y * p.cstride, 1, (p.width + 3) / 4, o);
        frames++;
    }
    if (o != stdout) fclose(o);
    fprintf(stderr, "%s: %ld AVI frames, %d pictures, %d errors, %c%c%c%c\n", argv[1], n, frames, errors,
           (char)si.fccHandler, (char)(si.fccHandler >> 8), (char)(si.fccHandler >> 16), (char)(si.fccHandler >> 24));
    iv4_close(d);
    return 0;
}
