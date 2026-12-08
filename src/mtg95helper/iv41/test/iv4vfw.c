/* test: play an IV41 AVI through Video for Windows (AVIStreamGetFrame) with the in-process decoder,
   and save frame N as a BMP. Usage: iv4vfw IN.avi FRAME OUT.bmp [BITS] */
#include <windows.h>
#include <vfw.h>
#include <stdio.h>
#include <stdlib.h>
#include "../iv41vfw.h"

static void logline(const char *s) { fprintf(stderr, "%s\n", s); }

int main(int argc, char **argv)
{
    PAVIFILE f; PAVISTREAM s; PGETFRAME gf; BITMAPINFOHEADER want, *bi; LONG i, n, t0;
    int bits = argc > 4 ? atoi(argv[4]) : 24, size; FILE *o; BITMAPFILEHEADER fh;
    DWORD start;
    if (argc < 4) return 2;
    printf("installed %d\n", iv41_install(logline));
    AVIFileInit();
    if (AVIFileOpenA(&f, argv[1], OF_READ, NULL) || AVIFileGetStream(f, &s, streamtypeVIDEO, 0)) { printf("cannot open\n"); return 1; }
    memset(&want, 0, sizeof want);
    want.biSize = sizeof want; want.biPlanes = 1; want.biBitCount = (WORD)bits; want.biCompression = BI_RGB;
    if (!(gf = AVIStreamGetFrameOpen(s, &want))) { printf("AVIStreamGetFrameOpen failed for %d bits\n", bits); return 1; }
    n = atoi(argv[2]); t0 = AVIStreamStart(s);
    start = GetTickCount();
    for (i = t0; i < t0 + n; i++) AVIStreamGetFrame(gf, i);
    bi = (BITMAPINFOHEADER *)AVIStreamGetFrame(gf, t0 + n);
    if (!bi) { printf("no frame\n"); return 1; }
    printf("%ld frames in %lu ms; frame %d: %ldx%ld %d bits\n", n + 1, GetTickCount() - start, n, bi->biWidth, bi->biHeight, bi->biBitCount);
    size = bi->biSizeImage ? bi->biSizeImage : ((bi->biWidth * bi->biBitCount + 31) / 32) * 4 * abs(bi->biHeight);
    memset(&fh, 0, sizeof fh);
    fh.bfType = 0x4D42; fh.bfOffBits = sizeof fh + bi->biSize + bi->biClrUsed * 4; fh.bfSize = fh.bfOffBits + size;
    o = fopen(argv[3], "wb"); fwrite(&fh, sizeof fh, 1, o); fwrite(bi, 1, bi->biSize + bi->biClrUsed * 4 + size, o); fclose(o);
    AVIStreamGetFrameClose(gf);
    return 0;
}
