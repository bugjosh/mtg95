/* mtg95: Indeo Video Interactive 4 (IV41) decoder interface over FFmpeg's decoder. */
#ifndef MTG95_IV4DEC_H
#define MTG95_IV4DEC_H
#include <stdint.h>

typedef struct IV4Dec IV4Dec;
typedef struct IV4Picture {
    const uint8_t *y, *u, *v;     /* YUV 4:1:0: u and v are a quarter of the width and height */
    int ystride, cstride, width, height;
} IV4Picture;

#define IV4_EXCEPTION 0xE0563441u  /* raised by a failed internal check (catch it around iv4_decode) */

IV4Dec *iv4_open(void);
/* decodes one AVI frame; *got = 1 when it produced a new picture. < 0: error (state kept) */
int  iv4_decode(IV4Dec *d, const void *data, int size, int *got);
int  iv4_picture(IV4Dec *d, IV4Picture *pic);   /* the latest picture; 0 if none yet */
void iv4_close(IV4Dec *d);
void iv4_set_log(void (*fn)(const char *line));  /* errors from the decoder, one line each */
#endif
