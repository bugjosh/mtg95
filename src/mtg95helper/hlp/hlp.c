/* hlp.c - read a Windows Help file (.hlp, WinHelp 3.1/4) and write it as HTML pages.
 *
 * Windows 10 and 11 have no WinHelp viewer, so the game's help (DUEL.HLP: Help > Help File, and the
 * context help in duels, the deck builder and World) would not open. Written from the published
 * description of the file format (Manfred Winterhoff's "helpfile.txt", the notes behind helpdeco);
 * no helpdeco code is used. What it reads: the internal file system, |SYSTEM, |TOPIC (stored or
 * LZ77-compressed blocks; not phrase-compressed text), |FONT (the 3.1 descriptors), |CONTEXT,
 * |CTXOMAP, the |bmN pictures (DIBs and monochrome DDBs) and the .CNT contents file next to the
 * .hlp. Every read is bounds-checked: a damaged file gives fewer or emptier pages, not a crash.
 *
 * Numbers that matter, checked against DUEL.HLP's own cross-references:
 *  - TOPICPOS (where a record is): block number * 16384 + offset in the block, its 12-byte header
 *    included; a record may run on into the next block.
 *  - Jumps hold the hash of the target's context string, which |CONTEXT turns into a TOPICOFFSET.
 *  - TOPICOFFSET (what browse links and the context maps point at): a counter that is set
 *    to block number * 0x8000 when a record starts in a new block, and grows by each text record's
 *    character count. A topic is found by the counter at its header record, or at its first text
 *    record (the two differ when that record starts in the next block).
 *  - Indents, spacing, tab stops and table column widths are in units of 10 twips (half a point).
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include "hlp.h"

#define DS 16384            /* topic block size once decompressed, and the TOPICPOS block unit */
#define MAXREC (1u << 20)   /* larger records are taken for damage */

/* ---------- bounded reading ---------- */
typedef struct { const BYTE *p, *e; int bad; } Rd;

static int have(Rd *r, size_t n) { if (r->bad || (size_t)(r->e - r->p) < n) { r->bad = 1; return 0; } return 1; }
static unsigned u8(Rd *r)  { return have(r, 1) ? *r->p++ : 0; }
static unsigned u16(Rd *r) { unsigned v; if (!have(r, 2)) return 0; v = r->p[0] | r->p[1] << 8; r->p += 2; return v; }
static short i16(Rd *r)    { return (short)u16(r); }
static long i32(Rd *r)     { DWORD v; if (!have(r, 4)) return 0; memcpy(&v, r->p, 4); r->p += 4; return (long)v; }
static void skip(Rd *r, size_t n) { if (have(r, n)) r->p += n; }
/* compressed numbers: bit 0 of the first byte chooses the short or the long form */
static unsigned cword(Rd *r)  { if (!have(r, 1)) return 0; return (*r->p & 1) ? u16(r) >> 1 : u8(r) >> 1; }
static int cint(Rd *r)        { if (!have(r, 1)) return 0; return (*r->p & 1) ? (int)(u16(r) >> 1) - 0x4000 : (int)(u8(r) >> 1) - 0x40; }
static long clong(Rd *r)      { if (!have(r, 1)) return 0; return (*r->p & 1) ? (long)((DWORD)i32(r) >> 1) - 0x40000000L : (long)(u16(r) >> 1) - 0x4000; }
static DWORD cdword(Rd *r)    { if (!have(r, 1)) return 0; return (*r->p & 1) ? (DWORD)i32(r) >> 1 : u16(r) >> 1; }

/* ---------- growable text buffer ---------- */
typedef struct { char *p; size_t n, cap; int oom; } Buf;

static void put(Buf *b, const char *s, size_t n)
{
    if (b->oom) return;
    if (b->n + n + 1 > b->cap) {
        size_t c = b->cap ? b->cap * 2 : 4096; char *q;
        while (c < b->n + n + 1) c *= 2;
        q = (char *)realloc(b->p, c);
        if (!q) { b->oom = 1; return; }
        b->p = q; b->cap = c;
    }
    memcpy(b->p + b->n, s, n); b->n += n; b->p[b->n] = 0;
}
static void puts_(Buf *b, const char *s) { put(b, s, strlen(s)); }
static void putf(Buf *b, const char *fmt, ...)
{
    char t[1024]; int n; va_list a;
    va_start(a, fmt); n = _vsnprintf(t, sizeof t - 1, fmt, a); va_end(a);
    if (n < 0) n = sizeof t - 1;
    t[n] = 0; put(b, t, (size_t)n);
}
static void put_esc(Buf *b, const char *s, size_t n)
{
    size_t i, from = 0;
    for (i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i]; const char *rep = NULL;
        if (c == '&') rep = "&amp;"; else if (c == '<') rep = "&lt;"; else if (c == '>') rep = "&gt;";
        else if (c == '"') rep = "&quot;"; else if (c < 0x20 && c != '\t') rep = "";
        if (rep) { put(b, s + from, i - from); puts_(b, rep); from = i + 1; }
    }
    put(b, s + from, n - from);
}
static int save(Buf *b, const char *dir, const char *name)
{
    char path[MAX_PATH]; FILE *f; size_t w;
    if (b->oom || _snprintf(path, sizeof path, "%s\\%s", dir, name) < 0) return 0;
    path[sizeof path - 1] = 0;
    if (!(f = fopen(path, "wb"))) return 0;
    w = fwrite(b->p ? b->p : "", 1, b->n, f);
    return fclose(f) == 0 && w == b->n;
}

/* ---------- the file ---------- */
typedef struct { DWORD pos; BYTE type; BYTE *buf; const BYTE *d1, *d2; DWORD n1, n2; } Rec;
typedef struct { DWORD pos; long off_hdr, off_first, bck, fwd, nonscroll, scroll; char *title; int rec0, nrec; } Topic;
typedef struct { BYTE attr, half, family; char face[33]; BYTE fg[3]; } Font;

struct Hlp {
    BYTE *file; DWORD size;
    char dir[MAX_PATH], base[MAX_PATH], title[256];
    Topic *topics; int ntopics; long end_off;
    Rec *recs; int nrecs;
    Font *fonts; int nfonts;
    long (*ctx)[2]; int nctx;
    long (*map)[2]; int nmap;
    int bad_records, bad_pictures, dead_links;
    void (*log)(const char *);
};

static void say(const Hlp *h, const char *fmt, ...)
{
    char t[512]; va_list a;
    if (!h->log) return;
    va_start(a, fmt); _vsnprintf(t, sizeof t - 1, fmt, a); va_end(a);
    t[sizeof t - 1] = 0; h->log(t);
}

/* internal file at OFF: a 9-byte header (reserved size, used size, flags), then the data */
static const BYTE *ifile_at(const Hlp *h, DWORD off, DWORD *len)
{
    DWORD used;
    if (off < 16 || off > h->size - 9) return NULL;
    memcpy(&used, h->file + off + 4, 4);
    if (used > h->size - off - 9) return NULL;
    *len = used;
    return h->file + off + 9;
}

/* B+ tree: call LEAF for every leaf page, in order; LEAF returns 0 to stop */
typedef int (*LeafFn)(Rd *page, unsigned entries, void *ctx);

static int btree(const BYTE *f, DWORD len, LeafFn leaf, void *ctx)
{
    Rd r = { f, f + len, 0 }; const BYTE *pages; DWORD plen, ps;
    int pg, levels, total, i, guard = 0;
    if (u16(&r) != 0x293B) return 0;
    u16(&r); ps = u16(&r); skip(&r, 16); i16(&r); i16(&r);
    pg = i16(&r); i16(&r); total = i16(&r); levels = i16(&r); i32(&r);
    if (r.bad || ps < 16) return 0;
    pages = r.p; plen = (DWORD)(r.e - r.p);
    for (i = 1; i < levels; i++) {                      /* index pages: go down to the first leaf */
        if (pg < 0 || (DWORD)(pg + 1) * ps > plen) return 0;
        pg = (short)(pages[pg * ps + 4] | pages[pg * ps + 5] << 8);
    }
    while (pg != -1) {
        Rd lr; unsigned n; int next;
        if (pg < 0 || (DWORD)(pg + 1) * ps > plen || guard++ > total) return 0;
        n = pages[pg * ps + 2] | pages[pg * ps + 3] << 8;
        next = (short)(pages[pg * ps + 6] | pages[pg * ps + 7] << 8);
        lr.p = pages + pg * ps + 8; lr.e = pages + (pg + 1) * ps; lr.bad = 0;
        if (!leaf(&lr, n, ctx)) return 1;
        pg = next;
    }
    return 1;
}

typedef struct { const char *name; long off; int found; } DirFind;
static int dir_leaf(Rd *r, unsigned n, void *c)
{
    DirFind *f = (DirFind *)c;
    while (n--) {
        const BYTE *s = r->p; size_t k; long off;
        while (r->p < r->e && *r->p) r->p++;
        if (r->p >= r->e) return 0;
        k = (size_t)(r->p - s); r->p++;
        off = i32(r);
        if (r->bad) return 0;
        if (k == strlen(f->name) && !memcmp(s, f->name, k)) { f->off = off; f->found = 1; return 0; }
    }
    return 1;
}

static const BYTE *ifile(const Hlp *h, const char *name, DWORD *len)
{
    DirFind f = { name, 0, 0 }; DWORD dlen; const BYTE *d; long dirstart;
    memcpy(&dirstart, h->file + 4, 4);
    if (!(d = ifile_at(h, (DWORD)dirstart, &dlen))) return NULL;
    btree(d, dlen, dir_leaf, &f);
    return f.found ? ifile_at(h, (DWORD)f.off, len) : NULL;
}

typedef struct { Hlp *h; } CtxLoad;
static int ctx_leaf(Rd *r, unsigned n, void *c)
{
    Hlp *h = ((CtxLoad *)c)->h;
    while (n--) {
        long hash = i32(r), off = i32(r);
        if (r->bad) return 0;
        h->ctx[h->nctx][0] = hash; h->ctx[h->nctx][1] = off; h->nctx++;
    }
    return 1;
}

/* LZ77 as WinHelp uses it: a flag byte for each 8 items, bit set = 12-bit distance + 4-bit length */
static DWORD lz77(const BYTE *s, DWORD n, BYTE *out, DWORD cap)
{
    DWORD i = 0, o = 0; int bit;
    while (i < n) {
        BYTE flags = s[i++];
        for (bit = 0; bit < 8 && i < n; bit++) {
            if (flags & (1 << bit)) {
                unsigned w, len, dist;
                if (i + 1 >= n) return o;
                w = s[i] | s[i + 1] << 8; i += 2;
                len = (w >> 12) + 3; dist = (w & 0xFFF) + 1;
                if (dist > o) return o;
                while (len-- && o < cap) { out[o] = out[o - dist]; o++; }
            } else if (o < cap) out[o++] = s[i++];
            else return o;
        }
    }
    return o;
}

/* copy N bytes at TOPICPOS POS out of the decompressed blocks (a record may span blocks) */
static int topic_read(BYTE **blk, DWORD *blen, int nb, DWORD pos, DWORD n, BYTE *out)
{
    DWORD b = pos / DS, o = pos % DS;
    if (o < 12) return 0;
    o -= 12;
    while (n) {
        DWORD take;
        if (b >= (DWORD)nb || o > blen[b]) return 0;
        take = blen[b] - o;
        if (take > n) take = n;
        memcpy(out, blk[b] + o, take);
        out += take; n -= take; b++; o = 0;
    }
    return 1;
}

static int load_topics(Hlp *h, const BYTE *top, DWORD tlen, int lz, DWORD bsize)
{
    int nb = (int)((tlen + bsize - 1) / bsize), b, cap = 0, lastblk = 0, cur = -1;
    BYTE **blk = (BYTE **)calloc(nb ? nb : 1, sizeof *blk); DWORD *blen = (DWORD *)calloc(nb ? nb : 1, sizeof *blen);
    long first, pos, cnt = 0; int guard = 0;
    if (!blk || !blen || tlen < 12) { free(blk); free(blen); return 0; }
    for (b = 0; b < nb; b++) {
        DWORD at = (DWORD)b * bsize, n = tlen - at < bsize ? tlen - at : bsize;
        if (!(blk[b] = (BYTE *)malloc(DS))) goto fail;
        if (n <= 12) continue;
        blen[b] = lz ? lz77(top + at + 12, n - 12, blk[b], DS - 12) : (n - 12 < DS - 12 ? n - 12 : DS - 12);
        if (!lz) memcpy(blk[b], top + at + 12, blen[b]);
    }
    memcpy(&first, top + 4, 4);
    for (pos = first; pos != -1 && guard++ < 1000000; ) {
        BYTE hd[21]; long bs, dl2, next, dl1; BYTE rt; Rec *r;
        if (!topic_read(blk, blen, nb, (DWORD)pos, 21, hd)) break;
        memcpy(&bs, hd, 4); memcpy(&dl2, hd + 4, 4); memcpy(&next, hd + 12, 4); memcpy(&dl1, hd + 16, 4); rt = hd[20];
        if (dl1 < 21 || bs < dl1 || (DWORD)bs > MAXREC) break;
        if (h->nrecs == cap) {
            Rec *q = (Rec *)realloc(h->recs, (cap = cap ? cap * 2 : 1024) * sizeof *q);
            if (!q) goto fail;
            h->recs = q;
        }
        r = &h->recs[h->nrecs];
        if (!(r->buf = (BYTE *)malloc((size_t)bs))) goto fail;
        if (!topic_read(blk, blen, nb, (DWORD)pos, (DWORD)bs, r->buf)) { free(r->buf); break; }
        r->pos = (DWORD)pos; r->type = rt;
        r->d1 = r->buf + 21; r->n1 = (DWORD)dl1 - 21;
        r->d2 = r->buf + dl1; r->n2 = (DWORD)(bs - dl1);
        h->nrecs++;
        if (rt != 2 && (DWORD)dl2 != r->n2) {
            say(h, "help file: its text is phrase-compressed, which this reader does not handle");
            goto fail;
        }
        /* topic offsets */
        if ((int)(pos / DS) != lastblk) { lastblk = (int)(pos / DS); cnt = (long)lastblk * 0x8000; }
        if (rt == 2) {
            Rd d = { r->d1, r->d1 + r->n1, 0 }; Topic *t; size_t tl;
            if (h->ntopics % 256 == 0) {
                Topic *q = (Topic *)realloc(h->topics, (h->ntopics + 256) * sizeof *q);
                if (!q) goto fail;
                h->topics = q;
            }
            t = &h->topics[cur = h->ntopics++];
            memset(t, 0, sizeof *t);
            t->pos = (DWORD)pos; t->off_hdr = cnt; t->off_first = -1;
            i32(&d); t->bck = i32(&d); t->fwd = i32(&d); i32(&d); t->nonscroll = i32(&d); t->scroll = i32(&d);
            if (d.bad) t->bck = t->fwd = t->nonscroll = t->scroll = -1;
            tl = strnlen((const char *)r->d2, r->n2);
            if ((t->title = (char *)malloc(tl + 1)) != NULL) { memcpy(t->title, r->d2, tl); t->title[tl] = 0; }
            t->rec0 = h->nrecs; t->nrec = 0;
        } else if (rt == 0x20 || rt == 0x23) {
            Rd d = { r->d1, r->d1 + r->n1, 0 };
            if (cur >= 0) {
                if (h->topics[cur].off_first == -1) h->topics[cur].off_first = cnt;
                h->topics[cur].nrec = h->nrecs - h->topics[cur].rec0;
            }
            clong(&d);
            cnt += (long)cword(&d);
        }
        if (next <= pos) break;
        pos = next;
    }
    h->end_off = cnt;
    for (b = 0; b < nb; b++) free(blk[b]);
    free(blk); free(blen);
    return h->ntopics > 0;
fail:
    for (b = 0; b < nb; b++) free(blk[b]);
    free(blk); free(blen);
    return 0;
}

static void load_fonts(Hlp *h)
{
    DWORD len; const BYTE *f = ifile(h, "|FONT", &len); Rd r; unsigned nf, nd, fo, dof, fsz, i;
    if (!f) return;
    r.p = f; r.e = f + len; r.bad = 0;
    nf = u16(&r); nd = u16(&r); fo = u16(&r); dof = u16(&r);
    if (r.bad || !nf || !nd || fo < 8 || dof <= fo || dof > len) return;
    if (fo >= 12) return;                    /* WinHelp 4 descriptors with styles: text keeps one font */
    fsz = (dof - fo) / nf;
    if (!(h->fonts = (Font *)calloc(nd, sizeof *h->fonts))) return;
    for (i = 0; i < nd && dof + 11 * (i + 1) <= len; i++) {
        const BYTE *d = f + dof + 11 * i; Font *t = &h->fonts[i]; unsigned face = d[3] | d[4] << 8;
        t->attr = d[0]; t->half = d[1]; t->family = d[2];
        memcpy(t->fg, d + 5, 3);
        if (face < nf && fo + (face + 1) * fsz <= len) {
            size_t k = strnlen((const char *)f + fo + face * fsz, fsz < 32 ? fsz : 32);
            memcpy(t->face, f + fo + face * fsz, k); t->face[k] = 0;
        }
        h->nfonts = (int)i + 1;
    }
}

Hlp *hlp_load(const char *path, void (*log)(const char *))
{
    Hlp *h = (Hlp *)calloc(1, sizeof *h); HANDLE f; DWORD got, len, slen; const BYTE *sys, *top, *cm;
    unsigned minor, flags; Rd r; char *s;
    if (!h) return NULL;
    h->log = log;
    f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) { say(h, "help file %s: cannot open it (error %lu)", path, GetLastError()); free(h); return NULL; }
    h->size = GetFileSize(f, NULL);
    if (h->size < 16 || h->size > (256u << 20) || !(h->file = (BYTE *)malloc(h->size)) ||
        !ReadFile(f, h->file, h->size, &got, NULL) || got != h->size) {
        CloseHandle(f); say(h, "help file %s: cannot read it", path); hlp_free(h); return NULL;
    }
    CloseHandle(f);
    lstrcpynA(h->dir, path, MAX_PATH);
    s = strrchr(h->dir, '\\');
    lstrcpynA(h->base, s ? s + 1 : h->dir, MAX_PATH);
    if (s) *s = 0; else strcpy(h->dir, ".");
    if ((s = strrchr(h->base, '.')) != NULL) *s = 0;
    if (*(DWORD *)h->file != 0x00035F3F) { say(h, "help file %s: not a WinHelp file", path); hlp_free(h); return NULL; }
    if (!(sys = ifile(h, "|SYSTEM", &slen))) { say(h, "help file %s: no |SYSTEM", path); hlp_free(h); return NULL; }
    r.p = sys; r.e = sys + slen; r.bad = 0;
    if (u16(&r) != 0x036C) { hlp_free(h); return NULL; }
    minor = u16(&r); u16(&r); i32(&r); flags = u16(&r);
    if (minor <= 16) { say(h, "help file %s: WinHelp 3.0 format, not handled", path); hlp_free(h); return NULL; }
    while (have(&r, 4)) {                                       /* |SYSTEM records: 1 = title */
        unsigned t = u16(&r), n = u16(&r);
        if (!have(&r, n)) break;
        if (t == 1 && n) { size_t k = strnlen((const char *)r.p, n); if (k > 255) k = 255; memcpy(h->title, r.p, k); h->title[k] = 0; }
        r.p += n;
    }
    if (!(top = ifile(h, "|TOPIC", &len)) ||
        !load_topics(h, top, len, flags == 4 || flags == 8, flags == 8 ? 2048 : 4096)) {
        say(h, "help file %s: its topics could not be read", path); hlp_free(h); return NULL;
    }
    load_fonts(h);
    if ((top = ifile(h, "|CONTEXT", &len)) != NULL && (h->ctx = (long (*)[2])malloc((len / 8 + 1) * sizeof *h->ctx)) != NULL) {
        CtxLoad c = { h };
        btree(top, len, ctx_leaf, &c);
    }
    if ((cm = ifile(h, "|CTXOMAP", &len)) != NULL && len >= 2) {
        unsigned n = cm[0] | cm[1] << 8, i;
        if (2 + 8 * n <= len && (h->map = (long (*)[2])malloc((n + 1) * sizeof *h->map)) != NULL) {
            for (i = 0; i < n; i++) { memcpy(&h->map[i][0], cm + 2 + 8 * i, 4); memcpy(&h->map[i][1], cm + 6 + 8 * i, 4); }
            h->nmap = (int)n;
        }
    }
    if (!h->title[0]) lstrcpynA(h->title, h->base, sizeof h->title);
    return h;
}

void hlp_free(Hlp *h)
{
    int i;
    if (!h) return;
    for (i = 0; i < h->nrecs; i++) free(h->recs[i].buf);
    for (i = 0; i < h->ntopics; i++) free(h->topics[i].title);
    free(h->recs); free(h->topics); free(h->fonts); free(h->ctx); free(h->map); free(h->file); free(h);
}

int hlp_topics(const Hlp *h) { return h->ntopics; }
const char *hlp_title(const Hlp *h) { return h->title; }
void hlp_stats(const Hlp *h, int *br, int *bp, int *dl) { *br = h->bad_records; *bp = h->bad_pictures; *dl = h->dead_links; }

/* the topic a TOPICOFFSET points into: exact start first, else the last topic starting before it */
static int topic_at(const Hlp *h, long off)
{
    int lo = 0, hi = h->ntopics - 1, best = -1, i;
    if (off < 0 || off >= h->end_off) return -1;
    for (i = 0; i < h->ntopics; i++)
        if (h->topics[i].off_hdr == off || h->topics[i].off_first == off) return i;
    while (lo <= hi) {
        int m = (lo + hi) / 2; long o = h->topics[m].off_first != -1 ? h->topics[m].off_first : h->topics[m].off_hdr;
        if (o <= off) { best = m; lo = m + 1; } else hi = m - 1;
    }
    return best;
}

/* where a jump goes. In WinHelp 3.1 and later files (the only ones loaded here) a jump holds the hash
   of the target's context string, not a TOPICOFFSET (that was 3.0), and |CONTEXT gives the topic.
   All 4,685 jumps in DUEL.HLP are hashes. A hash the file has no topic for is a dead link: the
   original WinHelp said "topic does not exist", and the page shows plain text. */
static int jump_target(Hlp *h, long v)
{
    int i;
    for (i = 0; i < h->nctx; i++) if (h->ctx[i][0] == v) return topic_at(h, h->ctx[i][1]);
    h->dead_links++;
    return -1;
}

int hlp_topic_by_id(const Hlp *h, long id)
{
    int i;
    for (i = 0; i < h->nmap; i++) if (h->map[i][0] == id) return topic_at(h, h->map[i][1]);
    return -1;
}

/* WinHelp's context-string hash: case-insensitive, over digits, letters, '.', '_' and '!' */
static int ctx_hash(const char *s, long *out)
{
    DWORD hv = 0;
    for (; *s; s++) {
        unsigned c = (unsigned char)*s, v;
        if (c >= '1' && c <= '9') v = c - '0';
        else if (c == '0') v = 10;
        else if (c >= 'A' && c <= 'Z') v = c - 'A' + 0x11;
        else if (c >= 'a' && c <= 'z') v = c - 'a' + 0x11;
        else if (c == '_') v = 0x0D;
        else if (c == '.') v = 0x0C;
        else if (c == '!') v = 0x0B;
        else return 0;
        hv = hv * 43 + v;
    }
    *out = (long)hv;
    return 1;
}

int hlp_topic_by_name(const Hlp *h, const char *name)
{
    long hv; int i;
    if (!ctx_hash(name, &hv)) return -1;
    for (i = 0; i < h->nctx; i++) if (h->ctx[i][0] == hv) return topic_at(h, h->ctx[i][1]);
    return -1;
}

/* ---------- pictures ---------- */
static DWORD runlen(const BYTE *s, DWORD n, BYTE *out, DWORD cap)
{
    DWORD i = 0, o = 0;
    while (i < n && o < cap) {
        BYTE c = s[i++];
        if (c & 0x80) { c &= 0x7F; while (c-- && i < n && o < cap) out[o++] = s[i++]; }
        else { BYTE v; if (i >= n) break; v = s[i++]; while (c-- && o < cap) out[o++] = v; }
    }
    return o;
}

/* write picture NUM (|bmNUM, its first image) as DIR\bmNUM.bmp; 1 if written */
static int write_picture(Hlp *h, int num, const char *dir)
{
    char name[32], path[MAX_PATH]; DWORD len, xd, yd, w, ht, cu, csize, hsize, coff, ncol, stride, need, got = 0;
    const BYTE *f, *pic; BYTE type, pack, *tmp = NULL, *pix = NULL; unsigned planes, bits; Rd r; long po; FILE *o;
    BITMAPFILEHEADER bf; BITMAPINFOHEADER bi; int ok = 0;
    sprintf(name, "|bm%d", num);
    if (!(f = ifile(h, name, &len)) || len < 8) return 0;
    if ((f[0] | f[1] << 8) != 0x506C && (f[0] | f[1] << 8) != 0x706C) return 0;
    memcpy(&po, f + 4, 4);
    if (po < 0 || (DWORD)po + 2 > len) return 0;
    pic = f + po; type = pic[0]; pack = pic[1];
    if (type != 5 && type != 6) return 0;                      /* metafiles are not shown */
    r.p = pic + 2; r.e = f + len; r.bad = 0;
    xd = cdword(&r); yd = cdword(&r); planes = cword(&r); bits = cword(&r);
    w = cdword(&r); ht = cdword(&r); cu = cdword(&r); cdword(&r);
    csize = cdword(&r); hsize = cdword(&r); coff = (DWORD)i32(&r); i32(&r);
    (void)xd; (void)yd; (void)hsize;
    if (r.bad || planes != 1 || !w || !ht || w > 8192 || ht > 8192 || (bits != 1 && bits != 4 && bits != 8 && bits != 24)) return 0;
    if (type == 5 && bits != 1) return 0;
    ncol = bits <= 8 ? (cu ? cu : 1u << bits) : 0;
    if (ncol > 256 || (type == 6 && !have(&r, ncol * 4))) return 0;
    stride = ((w * bits + 31) / 32) * 4;
    need = stride * ht;
    if (coff > (DWORD)(r.e - pic) || csize > (DWORD)(r.e - pic) - coff) return 0;
    if (!(pix = (BYTE *)calloc(1, need)) || !(tmp = (BYTE *)malloc(need * 2 + 64))) goto done;
    {
        const BYTE *src = pic + coff; DWORD sn = csize;
        BYTE *lzout = NULL;
        if (pack == 2 || pack == 3) {
            if (!(lzout = (BYTE *)malloc(need * 2 + 64))) goto done;
            sn = lz77(src, csize, lzout, need * 2 + 64); src = lzout;
        }
        if (pack == 1 || pack == 3) got = runlen(src, sn, tmp, need * 2 + 64);
        else { got = sn < need * 2 + 64 ? sn : need * 2 + 64; memcpy(tmp, src, got); }
        free(lzout);
    }
    if (type == 5) {                                           /* DDB rows are word-aligned */
        DWORD ds = ((w + 15) / 16) * 2, y;
        for (y = 0; y < ht && (y + 1) * ds <= got; y++) memcpy(pix + (ht - 1 - y) * stride, tmp + y * ds, ds);
    } else memcpy(pix, tmp, got < need ? got : need);
    if (got + stride < need) h->bad_pictures++;
    memset(&bf, 0, sizeof bf); memset(&bi, 0, sizeof bi);
    bi.biSize = sizeof bi; bi.biWidth = (LONG)w; bi.biHeight = (LONG)ht; bi.biPlanes = 1; bi.biBitCount = (WORD)bits;
    bi.biCompression = BI_RGB; bi.biSizeImage = need; bi.biClrUsed = ncol;
    bf.bfType = 0x4D42; bf.bfOffBits = sizeof bf + sizeof bi + ncol * 4; bf.bfSize = bf.bfOffBits + need;
    sprintf(name, "bm%d.bmp", num);
    _snprintf(path, sizeof path, "%s\\%s", dir, name); path[sizeof path - 1] = 0;
    if ((o = fopen(path, "wb")) != NULL) {
        static const BYTE mono[8] = { 0, 0, 0, 0, 255, 255, 255, 0 };
        fwrite(&bf, sizeof bf, 1, o); fwrite(&bi, sizeof bi, 1, o);
        if (type == 6) fwrite(r.p, 4, ncol, o); else fwrite(mono, 4, 2, o);
        fwrite(pix, 1, need, o);
        ok = fclose(o) == 0;
    }
done:
    free(pix); free(tmp);
    if (!ok) h->bad_pictures++;
    return ok;
}

/* ---------- topics as HTML ---------- */
typedef struct {
    Hlp *h; Buf *b;
    int font, span, link, para, para_text;
    char pstyle[200];
    BYTE *pics;            /* pictures used: written once */
    const char *dir;
} R;

static void span_close(R *r) { if (r->span) { puts_(r->b, "</span>"); r->span = 0; } }
static void link_close(R *r) { span_close(r); if (r->link) { puts_(r->b, "</a>"); r->link = 0; } }
static void para_open(R *r)
{
    if (r->para) return;
    putf(r->b, "<p%s%s%s>", r->pstyle[0] ? " style=\"" : "", r->pstyle, r->pstyle[0] ? "\"" : "");
    r->para = 1; r->para_text = 0;
}
static void para_close(R *r)
{
    if (!r->para) return;
    link_close(r);
    if (!r->para_text) puts_(r->b, "&nbsp;");
    puts_(r->b, "</p>\n");
    r->para = 0;
}
static void span_open(R *r)
{
    if (r->span) return;
    para_open(r);
    if (r->font >= 0 && r->font < r->h->nfonts) { putf(r->b, "<span class=\"f%d\">", r->font); r->span = 1; }
}
static void text(R *r, const char *s, size_t n)
{
    if (!n) return;
    span_open(r);
    put_esc(r->b, s, n);
    r->para_text = 1;
}
static void link_open(R *r, int topic, int popup, int plain)
{
    link_close(r);
    para_open(r);
    if (topic < 0) return;
    putf(r->b, "<a class=\"%s%s\" href=\"t%d.html\">", popup ? "p" : "j", plain ? "n" : "", topic);
    r->link = 1;
}
static void picture(R *r, int num, int where)
{
    if (num < 0 || num > 65535) return;
    if (!(r->pics[num / 8] & (1 << (num % 8)))) {
        r->pics[num / 8] |= (BYTE)(1 << (num % 8));
        write_picture(r->h, num, r->dir);
    }
    span_close(r);
    para_open(r);
    putf(r->b, "<img src=\"bm%d.bmp\" alt=\"\"%s>", num, where == 1 ? " class=\"l\"" : where == 2 ? " class=\"r\"" : "");
    r->para_text = 1;
}

/* paragraph information: returns 0 if it does not parse */
static int para_info(R *r, Rd *d)
{
    unsigned bits; int above = 0, below = 0, left = 0, right = 0, first = 0, tab = 0;
    u8(d); u8(d); u16(d);
    bits = u16(d);
    if (bits & 0x0001) clong(d);
    if (bits & 0x0002) above = cint(d);
    if (bits & 0x0004) below = cint(d);
    if (bits & 0x0008) cint(d);
    if (bits & 0x0010) left = cint(d);
    if (bits & 0x0020) right = cint(d);
    if (bits & 0x0040) first = cint(d);
    if (bits & 0x0100) { u8(d); i16(d); }
    if (bits & 0x0200) {
        int n = cint(d), i;
        for (i = 0; i < n && !d->bad; i++) { unsigned x = cword(d); if (!tab) tab = (int)(x & 0x3FFF); if (x & 0x4000) cword(d); }
    }
    /* units of 10 twips = half a point; the page shows points a quarter larger than WinHelp did */
    _snprintf(r->pstyle, sizeof r->pstyle, "%s%s%s",
              (bits & 0x0800) ? "text-align:center;" : (bits & 0x0400) ? "text-align:right;" : "", "", "");
    r->pstyle[sizeof r->pstyle - 1] = 0;
    {
        size_t k = strlen(r->pstyle);
        _snprintf(r->pstyle + k, sizeof r->pstyle - k, "%s%.4gpt;%s%.4gpt;%s%.4gpt;%s%.4gpt;%s%.4gpt",
                  "margin-top:", above * 0.625, "margin-bottom:", below * 0.625, "margin-left:", (left + (first < 0 ? 0 : 0)) * 0.625,
                  "margin-right:", right * 0.625, "text-indent:", first * 0.625);
        r->pstyle[sizeof r->pstyle - 1] = 0;
        if (tab > 0) { k = strlen(r->pstyle); _snprintf(r->pstyle + k, sizeof r->pstyle - k, ";tab-size:%dpt", (int)(tab * 0.625 + 0.5)); r->pstyle[sizeof r->pstyle - 1] = 0; }
    }
    return !d->bad;
}

/* formatting commands of one paragraph, until 0xFF; text comes from T, one string per command */
static int commands(R *r, Rd *d, const char **t, const char *te)
{
    for (;;) {
        const char *s = *t; unsigned c;
        while (*t < te && **t) (*t)++;
        text(r, s, (size_t)(*t - s));
        if (*t < te) (*t)++;
        c = u8(d);
        if (d->bad) return 0;
        switch (c) {
        case 0xFF: span_close(r); return 1;
        case 0x20: i32(d); break;
        case 0x21: i16(d); break;
        case 0x80: span_close(r); r->font = i16(d); break;
        case 0x81: span_close(r); para_open(r); puts_(r->b, "<br>"); r->para_text = 1; break;
        case 0x82: para_open(r); para_close(r); break;
        case 0x83: text(r, "\t", 1); break;
        case 0x86: case 0x87: case 0x88: {
            unsigned ty = u8(d); long size = clong(d); const BYTE *end;
            if (ty == 0x22) cword(d);
            if (size < 0 || !have(d, (size_t)size)) return 0;
            end = d->p + size;
            if (size >= 4 && ty != 0x05) {
                Rd p = { d->p, end, 0 }; unsigned kind = u16(&p), num = u16(&p);
                if (kind == 0) picture(r, (int)num, c == 0x87 ? 1 : c == 0x88 ? 2 : 0);
            }
            d->p = end;
            break;
        }
        case 0x89: link_close(r); break;
        case 0x8B: span_open(r); puts_(r->b, "&nbsp;"); r->para_text = 1; break;
        case 0x8C: span_open(r); puts_(r->b, "&#8209;"); r->para_text = 1; break;
        case 0xC8: case 0xCC: { int n = i16(d); if (n < 0) return 0; skip(d, (size_t)n); break; }
        case 0xE0: case 0xE1: case 0xE2: case 0xE3: case 0xE6: case 0xE7: {
            long off = i32(d);
            link_open(r, jump_target(r->h, off), c == 0xE0 || c == 0xE2 || c == 0xE6, c >= 0xE6);
            break;
        }
        case 0xEA: case 0xEB: case 0xEE: case 0xEF: {
            int n = i16(d); const BYTE *end; unsigned ty; long v; int topic = -1;
            if (n < 0 || !have(d, (size_t)n)) return 0;
            end = d->p + n;
            ty = u8(d); v = i32(d);
            if (ty == 0 || ty == 1) topic = jump_target(r->h, v);
            else if (ty == 4 || ty == 6) {                     /* another file, or a named window */
                const char *fn = (const char *)d->p, *wn = NULL; size_t k;
                if (ty == 6) { k = strnlen(fn, (size_t)(end - d->p)); wn = fn; fn = fn + k + 1; }
                (void)wn;
                if ((const BYTE *)fn < end) {
                    char want[MAX_PATH]; const char *b2 = strrchr(fn, '\\'); b2 = b2 ? b2 + 1 : fn;
                    lstrcpynA(want, b2, MAX_PATH);
                    if (strchr(want, '.')) *strchr(want, '.') = 0;
                    if (!_stricmp(want, r->h->base) || !*want) {
                        int i;
                        for (i = 0; i < r->h->nctx; i++) if (r->h->ctx[i][0] == v) { topic = topic_at(r->h, r->h->ctx[i][1]); break; }
                    }
                }
            }
            link_open(r, topic, c == 0xEA || c == 0xEE, c >= 0xEE);
            d->p = end;
            break;
        }
        default:
            return 0;
        }
    }
}

static void record_html(R *r, const Rec *rec)
{
    Rd d = { rec->d1, rec->d1 + rec->n1, 0 };
    const char *t = (const char *)rec->d2, *te = t + rec->n2;
    int ok = 1, table = rec->type == 0x23, col = -1, ncols = 0, i;
    clong(&d); cword(&d);
    if (table) {
        unsigned ty;
        ncols = (int)u8(&d); ty = u8(&d);
        if (ty == 0 || ty == 2) i16(&d);
        puts_(r->b, "<table class=\"t\"><colgroup>");
        for (i = 0; i < ncols && !d.bad; i++) { int w = i16(&d); i16(&d); putf(r->b, "<col style=\"width:%.4gpt\">", w * 0.625); }
        puts_(r->b, "</colgroup><tr>");
    }
    for (;;) {
        if (table) {
            int c = i16(&d);
            if (d.bad) { ok = 0; break; }
            if (c == -1) break;
            skip(&d, 3);
            if (c != col) {
                if (col >= 0) puts_(r->b, "</td>");
                if (c < col) { puts_(r->b, "</tr><tr>"); col = -1; }
                while (++col < c) puts_(r->b, "<td></td>");
                puts_(r->b, "<td>");
                col = c;
            }
        }
        if (!para_info(r, &d) || !commands(r, &d, &t, te)) { ok = 0; para_close(r); break; }
        para_close(r);
        if (!table) break;
    }
    if (table) { if (col >= 0) puts_(r->b, "</td>"); puts_(r->b, "</tr></table>\n"); }
    if (!ok || d.p != d.e) r->h->bad_records++;
}

static void page_head(Buf *b, const Hlp *h, const char *title)
{
    puts_(b, "<!DOCTYPE html>\n<html><head><meta charset=\"windows-1252\"><title>");
    put_esc(b, title, strlen(title));
    puts_(b, "</title><link rel=\"stylesheet\" href=\"help.css\"></head>\n<body>\n");
    (void)h;
}

static int write_topic(R *r, int k)
{
    Hlp *h = r->h; Topic *t = &h->topics[k]; Buf b = { 0 }; int i, ns = 0, prev, next;
    char name[32];
    r->b = &b; r->font = -1; r->span = r->link = r->para = 0;
    page_head(&b, h, t->title ? t->title : "");
    prev = t->bck != -1 ? topic_at(h, t->bck) : -1;
    next = t->fwd != -1 ? topic_at(h, t->fwd) : -1;
    puts_(&b, "<div class=\"bar\"><a href=\"index.html\">Contents</a>");
    if (prev >= 0) putf(&b, "<a href=\"t%d.html\">&laquo; Previous</a>", prev); else puts_(&b, "<span>&laquo; Previous</span>");
    if (next >= 0) putf(&b, "<a href=\"t%d.html\">Next &raquo;</a>", next); else puts_(&b, "<span>Next &raquo;</span>");
    puts_(&b, "<span class=\"file\">"); put_esc(&b, h->title, strlen(h->title)); puts_(&b, "</span></div>\n");
    for (i = t->rec0; i < t->rec0 + t->nrec && i < h->nrecs; i++) {
        const Rec *rec = &h->recs[i];
        int in_ns = t->nonscroll != -1 && (t->scroll == -1 || rec->pos < (DWORD)t->scroll);
        if (rec->type != 0x20 && rec->type != 0x23) continue;
        if (in_ns && ns == 0) { puts_(&b, "<div class=\"ns\">\n"); ns = 1; }
        if (!in_ns && ns != 2) { if (ns == 1) puts_(&b, "</div>\n"); puts_(&b, "<div class=\"sc\">\n"); ns = 2; }
        record_html(r, rec);
    }
    if (ns) puts_(&b, "</div>\n");
    puts_(&b, "</body></html>\n");
    sprintf(name, "t%d.html", k);
    i = save(&b, r->dir, name);
    free(b.p);
    return i;
}

/* ---------- style sheet: fonts, and the game's own TrueType fonts embedded ---------- */
static const char B64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static void put_b64(Buf *b, const BYTE *s, DWORD n)
{
    DWORD i; char q[4];
    for (i = 0; i + 2 < n; i += 3) {
        q[0] = B64[s[i] >> 2]; q[1] = B64[(s[i] & 3) << 4 | s[i + 1] >> 4];
        q[2] = B64[(s[i + 1] & 15) << 2 | s[i + 2] >> 6]; q[3] = B64[s[i + 2] & 63]; put(b, q, 4);
    }
    if (n - i == 1) { q[0] = B64[s[i] >> 2]; q[1] = B64[(s[i] & 3) << 4]; q[2] = q[3] = '='; put(b, q, 4); }
    else if (n - i == 2) { q[0] = B64[s[i] >> 2]; q[1] = B64[(s[i] & 3) << 4 | s[i + 1] >> 4]; q[2] = B64[(s[i + 1] & 15) << 2]; q[3] = '='; put(b, q, 4); }
}

/* family name (name ID 1) of a TrueType file */
static int ttf_family(const BYTE *f, DWORD n, char *out, size_t cap)
{
    unsigned nt, i, k;
    if (n < 12) return 0;
    nt = f[4] << 8 | f[5];
    for (i = 0; i < nt && 12 + 16 * (i + 1) <= n; i++) {
        const BYTE *e = f + 12 + 16 * i; DWORD off = (DWORD)e[8] << 24 | e[9] << 16 | e[10] << 8 | e[11];
        unsigned cnt, so;
        if (memcmp(e, "name", 4) || off + 6 > n) continue;
        cnt = f[off + 2] << 8 | f[off + 3]; so = f[off + 4] << 8 | f[off + 5];
        for (k = 0; k < cnt && off + 6 + 12 * (k + 1) <= n; k++) {
            const BYTE *r = f + off + 6 + 12 * k;
            unsigned pid = r[0] << 8 | r[1], nid = r[6] << 8 | r[7], len = r[8] << 8 | r[9], so2 = r[10] << 8 | r[11];
            DWORD at = off + so + so2; size_t j, o = 0;
            if (nid != 1 || at + len > n) continue;
            if (pid == 3 || pid == 0) { for (j = 1; j < len && o + 1 < cap; j += 2) out[o++] = (char)f[at + j]; }
            else for (j = 0; j < len && o + 1 < cap; j++) out[o++] = (char)f[at + j];
            out[o] = 0;
            return o > 0;
        }
    }
    return 0;
}

static void embed_fonts(const Hlp *h, Buf *b)
{
    char pat[MAX_PATH], path[MAX_PATH], fam[64]; WIN32_FIND_DATAA fd; HANDLE s; int i;
    _snprintf(pat, sizeof pat, "%s\\*.ttf", h->dir); pat[sizeof pat - 1] = 0;
    if ((s = FindFirstFileA(pat, &fd)) == INVALID_HANDLE_VALUE) return;
    do {
        HANDLE f; DWORD n, got; BYTE *data; int used = 0;
        _snprintf(path, sizeof path, "%s\\%s", h->dir, fd.cFileName); path[sizeof path - 1] = 0;
        if (fd.nFileSizeLow > (4u << 20) || fd.nFileSizeHigh) continue;
        f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        if (f == INVALID_HANDLE_VALUE) continue;
        n = GetFileSize(f, NULL);
        data = (BYTE *)malloc(n ? n : 1);
        if (data && ReadFile(f, data, n, &got, NULL) && got == n && ttf_family(data, n, fam, sizeof fam)) {
            for (i = 0; i < h->nfonts; i++) if (!_stricmp(h->fonts[i].face, fam)) used = 1;
            if (used) {
                puts_(b, "@font-face{font-family:\""); puts_(b, fam);
                puts_(b, "\";src:url(data:font/ttf;base64,"); put_b64(b, data, n); puts_(b, ") format(\"truetype\")}\n");
            }
        }
        free(data);
        CloseHandle(f);
    } while (FindNextFileA(s, &fd));
    FindClose(s);
}

static int write_css(const Hlp *h, const char *dir)
{
    Buf b = { 0 }; int i, ok;
    embed_fonts(h, &b);
    puts_(&b,
          "body{margin:0;background:#fff;color:#000;font:10pt \"MS Sans Serif\",\"Microsoft Sans Serif\",Tahoma,sans-serif}\n"
          ".bar{position:sticky;top:0;background:#ece9d8;border-bottom:1px solid #a0a0a0;padding:5px 10px;font:10pt Tahoma,\"Segoe UI\",sans-serif;z-index:1}\n"
          ".bar a,.bar span{margin-right:14px}.bar span{color:#999}.bar .file{float:right;color:#555}\n"
          ".ns{background:#f4f2ea;border-bottom:1px solid #c8c4b4;padding:6px 14px}\n"
          ".sc{padding:6px 14px 30px}\n"
          "p{margin:0;white-space:pre-wrap;tab-size:36pt}\n"
          "img.l{float:left;margin:0 8px 4px 0}img.r{float:right;margin:0 0 4px 8px}\n"
          "a.j,a.p{color:#008000;text-decoration:underline}a.p{text-decoration-style:dotted}\n"
          "a.jn,a.pn{color:inherit;text-decoration:none}a.jn:hover,a.pn:hover{text-decoration:underline}\n"
          "table.t{border-collapse:collapse;table-layout:fixed}table.t td{vertical-align:top;padding:0}\n"
          "ul.toc{list-style:none;padding-left:18px}ul.toc li{margin:2px 0}ul.toc summary{cursor:pointer;font-weight:bold}\n"
          "ul.toc .missing{color:#888}h1{font:bold 14pt Tahoma,\"Segoe UI\",sans-serif;margin:12px 14px 4px}\n");
    for (i = 0; i < h->nfonts; i++) {
        const Font *f = &h->fonts[i]; int dflt = f->fg[0] == 1 && f->fg[1] == 1 && f->fg[2] == 0;
        putf(&b, ".f%d{font-family:\"%s\",%s;font-size:%.4gpt", i, f->face,
             f->family == 2 ? "\"Times New Roman\",serif" : f->family == 4 ? "\"Courier New\",monospace" : "\"Microsoft Sans Serif\",Tahoma,sans-serif",
             f->half * 0.625);
        if (f->attr & 1) puts_(&b, ";font-weight:bold");
        if (f->attr & 2) puts_(&b, ";font-style:italic");
        if (f->attr & (4 | 0x10)) puts_(&b, f->attr & 0x10 ? ";text-decoration:underline double" : ";text-decoration:underline");
        if (f->attr & 8) puts_(&b, ";text-decoration:line-through");
        if (f->attr & 0x20) puts_(&b, ";font-variant:small-caps");
        if (!dflt) putf(&b, ";color:#%02x%02x%02x", f->fg[0], f->fg[1], f->fg[2]);
        puts_(&b, "}\n");
    }
    ok = save(&b, dir, "help.css");
    free(b.p);
    return ok;
}

/* ---------- contents ---------- */
/* the one topic titled TITLE (case ignored), or else titled TITLE without a closing " (...)";
   -1 if none or more than one. For contents entries whose context string the file lacks:
   DUEL.CNT names 5 such (typos such as Mana_Sources for Mana_Source), which WinHelp answered
   with "topic does not exist". */
static int topic_by_title(const Hlp *h, const char *title)
{
    char t[256]; char *p; int pass, i, found;
    lstrcpynA(t, title, sizeof t);
    for (pass = 0; pass < 2; pass++) {
        if (pass == 1) {
            size_t n = strlen(t);
            char *q;
            if (n < 4 || t[n - 1] != ')' || !(p = strstr(t, " ("))) break;
            while ((q = strstr(p + 1, " (")) != NULL) p = q;      /* the last " (" */
            *p = 0;
        }
        for (found = -1, i = 0; i < h->ntopics; i++)
            if (h->topics[i].title && !_stricmp(h->topics[i].title, t)) {
                if (found >= 0) { found = -2; break; }
                found = i;
            }
        if (found >= 0) return found;
        if (found == -2) return -1;
    }
    return -1;
}

static int write_index(const Hlp *h, const char *dir)
{
    char path[MAX_PATH], line[1024], title[256]; FILE *f; Buf b = { 0 }, body = { 0 }; int depth = 0, ok, i;
    lstrcpynA(title, h->title, sizeof title);
    _snprintf(path, sizeof path, "%s\\%s.cnt", h->dir, h->base); path[sizeof path - 1] = 0;
    if ((f = fopen(path, "rb")) != NULL) {
        while (fgets(line, sizeof line, f)) {
            char *s = line, *eq, *e; int lvl;
            for (e = s + strlen(s); e > s && (e[-1] == '\r' || e[-1] == '\n' || e[-1] == ' '); ) *--e = 0;
            if (*s == ':') { if (!_strnicmp(s, ":Title ", 7)) lstrcpynA(title, s + 7, sizeof title); continue; }
            if (*s < '1' || *s > '9') continue;
            lvl = (int)strtol(s, &s, 10);
            while (*s == ' ') s++;
            if (lvl < 1 || lvl > 9) continue;
            while (depth >= lvl) { puts_(&body, "</ul></details></li>\n"); depth--; }
            if ((eq = strchr(s, '=')) != NULL) {
                char ctx[256]; int k; char *at;
                *eq = 0; lstrcpynA(ctx, eq + 1, sizeof ctx);
                if ((at = strpbrk(ctx, "@>")) != NULL) *at = 0;
                if ((k = hlp_topic_by_name(h, ctx)) < 0) k = topic_by_title(h, s);
                if (k >= 0) { putf(&body, "<li><a href=\"t%d.html\">", k); put_esc(&body, s, strlen(s)); puts_(&body, "</a></li>\n"); }
                else { puts_(&body, "<li class=\"missing\">"); put_esc(&body, s, strlen(s)); puts_(&body, "</li>\n"); }
            } else {
                while (depth < lvl - 1) { puts_(&body, "<li><details><summary></summary><ul class=\"toc\">\n"); depth++; }
                puts_(&body, "<li><details><summary>"); put_esc(&body, s, strlen(s)); puts_(&body, "</summary><ul class=\"toc\">\n");
                depth = lvl;
            }
        }
        fclose(f);
        while (depth > 0) { puts_(&body, "</ul></details></li>\n"); depth--; }
    } else {                                                     /* no contents file: every topic */
        for (i = 0; i < h->ntopics; i++) {
            putf(&body, "<li><a href=\"t%d.html\">", i);
            put_esc(&body, h->topics[i].title ? h->topics[i].title : "", h->topics[i].title ? strlen(h->topics[i].title) : 0);
            puts_(&body, "</a></li>\n");
        }
    }
    page_head(&b, h, title);
    puts_(&b, "<div class=\"bar\"><span class=\"file\">"); put_esc(&b, h->title, strlen(h->title));
    puts_(&b, "</span>Contents</div>\n<h1>"); put_esc(&b, title, strlen(title));
    puts_(&b, "</h1>\n<ul class=\"toc\">\n");
    if (body.p) put(&b, body.p, body.n);
    puts_(&b, "</ul>\n</body></html>\n");
    ok = save(&b, dir, "index.html");
    free(b.p); free(body.p);
    return ok;
}

int hlp_write_html(const Hlp *hc, const char *dir)
{
    Hlp *h = (Hlp *)hc; R r; int k, n = 0;
    memset(&r, 0, sizeof r);
    r.h = h; r.dir = dir;
    if (!(r.pics = (BYTE *)calloc(65536 / 8, 1))) return -1;
    h->bad_records = h->bad_pictures = h->dead_links = 0;
    if (!write_css(h, dir)) { free(r.pics); return -1; }
    for (k = 0; k < h->ntopics; k++) n += write_topic(&r, k);
    free(r.pics);
    if (!write_index(h, dir)) return -1;
    return n;
}
