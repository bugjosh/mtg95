/* mtg95: an Indeo 4 (IV41) Video for Windows decompressor, installed for this process only. */
#ifndef MTG95_IV41VFW_H
#define MTG95_IV41VFW_H
/* log: optional, gets one line per event; returns how many of the two FOURCC spellings installed */
int iv41_install(void (*log)(const char *line));
/* tells the decoder that `bytes` bytes of a frame were just read into buf (the helper calls it from its
   AVIStreamRead hook): ICDecompressEx callers such as MAGVID.DLL leave the input format's biSizeImage
   at the stream's largest frame, and the frame's real size comes from here */
void iv41_frame_read(const void *buf, long bytes);
#endif
