/* test: the decoder's memory over many movies. Opens FILE.avi, decodes every frame the way MAGVID.DLL
   asks (ICDecompressEx, whole frame), closes everything, N times, and prints the process's private
   memory and handle count as it goes: both must level off.
   Usage: iv4leak FILE.avi [N] */
#include <windows.h>
#include <vfw.h>
#include <psapi.h>
#include <stdio.h>
#include <stdlib.h>
#include "../iv41vfw.h"

static void logline(const char *s) { (void)s; }

static int play(const char *path)
{
    PAVIFILE f; PAVISTREAM s; HIC h; LONG i, n, bytes, fmtsize = 0; BITMAPINFOHEADER *in, out; ICDECOMPRESSEX ex;
    BYTE *src, *dst; int frames = 0;
    if (AVIFileOpenA(&f, path, OF_READ, NULL) || AVIFileGetStream(f, &s, streamtypeVIDEO, 0)) return -1;
    AVIStreamReadFormat(s, AVIStreamStart(s), NULL, &fmtsize);
    in = (BITMAPINFOHEADER *)calloc(1, fmtsize + 64);
    AVIStreamReadFormat(s, AVIStreamStart(s), in, &fmtsize);
    memset(&out, 0, sizeof out);
    out.biSize = sizeof out; out.biWidth = in->biWidth; out.biHeight = abs(in->biHeight); out.biPlanes = 1;
    out.biBitCount = 16; out.biCompression = BI_RGB; out.biSizeImage = ((out.biWidth * 16 + 31) / 32) * 4 * out.biHeight;
    h = ICLocate(ICTYPE_VIDEO, 0, in, NULL, ICMODE_DECOMPRESS);
    if (!h) { free(in); AVIStreamRelease(s); AVIFileRelease(f); return -2; }
    src = (BYTE *)malloc(4 << 20); dst = (BYTE *)malloc(out.biSizeImage);
    memset(&ex, 0, sizeof ex);
    ex.lpbiSrc = in; ex.lpbiDst = &out; ex.lpDst = dst; ex.dxSrc = ex.dxDst = out.biWidth; ex.dySrc = ex.dyDst = out.biHeight;
    if (ICSendMessage(h, ICM_DECOMPRESSEX_BEGIN, (DWORD_PTR)&ex, sizeof ex) == ICERR_OK) {
        n = AVIStreamLength(s);
        for (i = AVIStreamStart(s); i < AVIStreamStart(s) + n; i++) {
            bytes = 0;
            if (AVIStreamRead(s, i, 1, src, 4 << 20, &bytes, NULL) || bytes <= 0) continue;
            iv41_frame_read(src, bytes);
            ex.lpSrc = src; in->biSizeImage = bytes; ex.dwFlags = 0;
            if (ICSendMessage(h, ICM_DECOMPRESSEX, (DWORD_PTR)&ex, sizeof ex) == ICERR_OK) frames++;
        }
        ICSendMessage(h, ICM_DECOMPRESSEX_END, 0, 0);
    }
    ICClose(h);
    free(src); free(dst); free(in);
    AVIStreamRelease(s); AVIFileRelease(f);
    return frames;
}

int main(int argc, char **argv)
{
    int i, n = argc > 2 ? atoi(argv[2]) : 200, frames = 0;
    PROCESS_MEMORY_COUNTERS_EX m; DWORD handles;
    if (argc < 2) { printf("usage: iv4leak FILE.avi [N]\n"); return 2; }
    iv41_install(logline);
    AVIFileInit();
    for (i = 1; i <= n; i++) {
        frames = play(argv[1]);
        if (frames < 0) { printf("%s: %s\n", argv[1], frames == -1 ? "cannot open" : "no decoder"); return 1; }
        if (i == 1 || i % (n / 10 ? n / 10 : 1) == 0) {
            GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS *)&m, sizeof m);
            GetProcessHandleCount(GetCurrentProcess(), &handles);
            printf("movie %4d (%d frames): private %6lu KB, handles %lu\n", i, frames, (unsigned long)(m.PrivateUsage >> 10), handles);
        }
    }
    AVIFileExit();
    return 0;
}
