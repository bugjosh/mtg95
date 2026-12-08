/* mtg95: little-endian bit reader and flat VLC lookup with FFmpeg's get_bits.h interface.
   Reads 8 bytes at a time: every buffer given to it must have at least 16 zero bytes after it. */
#ifndef MTG95_GET_BITS_H
#define MTG95_GET_BITS_H
#include "ffcompat.h"
/* only the little-endian reader (BITSTREAM_READER_LE) is provided; ivi_dsp.c includes this without reading bits */

typedef struct GetBitContext {
    const uint8_t *buffer;
    int index, size_in_bits, size_in_bits_plus8;
} GetBitContext;

typedef int16_t VLCBaseType;
typedef struct VLCElem { VLCBaseType sym, len; } VLCElem;
typedef struct VLC { int bits; VLCElem *table; int table_size, table_allocated; } VLC;
#define VLC_INIT_USE_STATIC 1
#define VLC_INIT_INPUT_LE   4
#define VLC_INIT_OUTPUT_LE  8
int  ff_vlc_init_sparse(VLC *vlc, int nb_bits, int nb_codes,
                        const void *bits, int bits_wrap, int bits_size,
                        const void *codes, int codes_wrap, int codes_size,
                        const void *symbols, int symbols_wrap, int symbols_size, int flags);
#define vlc_init(vlc, nb_bits, nb_codes, bits, bw, bs, codes, cw, cs, flags) \
    ff_vlc_init_sparse(vlc, nb_bits, nb_codes, bits, bw, bs, codes, cw, cs, NULL, 0, 0, flags)
void ff_vlc_free(VLC *vlc);

static __inline uint64_t gb_peek(const GetBitContext *s)
{
    uint64_t v;
    memcpy(&v, s->buffer + (s->index >> 3), 8);
    return v >> (s->index & 7);                       /* >= 57 valid bits */
}
static __inline void skip_bits_long(GetBitContext *s, int n)
{
    s->index += av_clip(n, -s->index, s->size_in_bits_plus8 - s->index);
}
static __inline void skip_bits(GetBitContext *s, int n) { skip_bits_long(s, n); }
static __inline void skip_bits1(GetBitContext *s) { skip_bits_long(s, 1); }
static __inline unsigned show_bits(const GetBitContext *s, int n)
{
    return n <= 0 ? 0 : (unsigned)(gb_peek(s) & ((1ull << n) - 1));
}
static __inline unsigned get_bits(GetBitContext *s, int n)
{
    unsigned v = show_bits(s, n);
    skip_bits_long(s, n);
    return v;
}
static __inline unsigned get_bits_long(GetBitContext *s, int n) { return get_bits(s, n); }
static __inline unsigned get_bits1(GetBitContext *s) { return get_bits(s, 1); }
static __inline int get_bits_count(const GetBitContext *s) { return s->index; }
static __inline int get_bits_left(const GetBitContext *s) { return s->size_in_bits - s->index; }
static __inline void align_get_bits(GetBitContext *s) { skip_bits_long(s, (-s->index) & 7); }
static __inline int init_get_bits8(GetBitContext *s, const uint8_t *buf, int byte_size)
{
    static const uint8_t zero[16] = { 0 };
    if (byte_size < 0 || byte_size > INT_MAX / 8 - 8 || !buf) {
        s->buffer = zero; s->index = s->size_in_bits = 0; s->size_in_bits_plus8 = 8;
        return AVERROR_INVALIDDATA;
    }
    s->buffer = buf;
    s->index = 0;
    s->size_in_bits = byte_size * 8;
    s->size_in_bits_plus8 = s->size_in_bits + 8;
    return 0;
}
static __inline int init_get_bits(GetBitContext *s, const uint8_t *buf, int bit_size)
{
    int r = init_get_bits8(s, buf, (bit_size + 7) >> 3);
    if (!r) { s->size_in_bits = bit_size; s->size_in_bits_plus8 = bit_size + 8; }
    return r;
}
/* flat table: one lookup of nb_bits; an unknown code gives -1 and consumes nothing */
static __inline int get_vlc2(GetBitContext *s, const VLCElem *table, int bits, int max_depth)
{
    const VLCElem *e = &table[show_bits(s, bits)];
    (void)max_depth;
    skip_bits_long(s, e->len);
    return e->sym;
}
#endif
