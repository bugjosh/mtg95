"""Explore a WinHelp 3.1/4 .hlp file: internal files, |SYSTEM, |TOPIC blocks and records, and check
how topic offsets are counted against the file's own cross-references (browse links, |CONTEXT).
Usage: python -I hlpexplore.py FILE.HLP"""
import struct, sys

d = open(sys.argv[1], 'rb').read()
magic, dirstart = struct.unpack_from('<Ii', d, 0)
assert magic == 0x35F3F


def ifile(off):
    reserved, used, fl = struct.unpack_from('<IIB', d, off)
    return d[off + 9: off + 9 + used]


def btree(data):
    m, flags, pagesize = struct.unpack_from('<HHH', data, 0)
    assert m == 0x293B, hex(m)
    struc = data[6:22].split(b'\0')[0].decode()
    _, splits, root, _, total, nlevels, entries = struct.unpack_from('<hhhhhhI', data, 22)
    pages = data[38:]
    pg = root
    for _ in range(nlevels - 1):
        pg = struct.unpack_from('<h', pages, pg * pagesize + 4)[0]     # first child
    out = []
    while pg != -1:
        q = pg * pagesize
        _, n, prev, nxt = struct.unpack_from('<HHhh', pages, q)
        out.append((q + 8, n)); pg = nxt
    return struc, pages, out


struc, pages, leaves = btree(ifile(dirstart))
files = {}
for q, n in leaves:
    for _ in range(n):
        e = pages.index(b'\0', q); files[pages[q:e].decode('latin-1')] = struct.unpack_from('<i', pages, e + 1)[0]; q = e + 5
sysd = ifile(files['|SYSTEM'])
smagic, minor, major, gendate, flags = struct.unpack_from('<HHHiH', sysd, 0)
print('SYSTEM minor', minor, 'major', major, 'flags', flags)
p = 12
while p + 4 <= len(sysd):
    t, n = struct.unpack_from('<HH', sysd, p); v = sysd[p + 4:p + 4 + n]
    print('  rec', t, n, v[:60])
    p += 4 + n
blocksize = 2048 if flags == 8 else 4096
compressed = flags in (4, 8)
DS = 0x4000


def lz77(src):
    out = bytearray(); i = 0
    while i < len(src):
        c = src[i]; i += 1
        for bit in range(8):
            if i >= len(src): break
            if c & (1 << bit):
                w = src[i] | (src[i + 1] << 8); i += 2
                ln = (w >> 12) + 3; dist = (w & 0xFFF) + 1
                for _ in range(ln): out.append(out[-dist])
            else:
                out.append(src[i]); i += 1
    return bytes(out)


top = ifile(files['|TOPIC'])
nblocks = (len(top) + blocksize - 1) // blocksize
blocks = []
for b in range(nblocks):
    raw = top[b * blocksize:(b + 1) * blocksize]
    hdr = struct.unpack_from('<iii', raw, 0)
    data = lz77(raw[12:]) if compressed else raw[12:]
    blocks.append((hdr, data))
print('topic blocks', nblocks, 'first headers', [h for h, _ in blocks[:3]], 'decompressed sizes', [len(x) for _, x in blocks[:5]])
# stream: TOPICPOS = block*DS + 12 + offset-in-data (hypothesis)
def at(pos, n):
    b, o = divmod(pos, DS); o -= 12
    out = bytearray()
    while len(out) < n:
        data = blocks[b][1]
        take = data[o:o + n - len(out)]; out += take
        b += 1; o = 0
        if b >= len(blocks): break
    return bytes(out)

pos = blocks[0][0][1]
recs = []
while pos != -1 and len(recs) < 100000:
    hdr = at(pos, 21)
    bs, dl2, prevb, nextb, dl1, rt = struct.unpack('<iiiiiB', hdr)
    body = at(pos, bs)
    ld1 = body[21:dl1]; ld2 = body[dl1:bs]
    recs.append((pos, rt, dl1, dl2, ld1, ld2))
    if nextb <= pos: break
    pos = nextb
from collections import Counter
print('records', len(recs), Counter(r[1] for r in recs))
print('stored ld2 == DataLen2 for all:', all(len(r[5]) == r[3] for r in recs))
tops = [r for r in recs if r[1] == 2]
print('topics', len(tops))
for r in tops[:4]:
    print('  topic hdr at', hex(r[0]), struct.unpack_from('<iiiiiii', r[4], 0), r[5].split(b'\0')[0])


def scanword(b, i):
    if b[i] & 1: return (b[i] | (b[i + 1] << 8)) >> 1, i + 2
    return b[i] >> 1, i + 1


def scanlong(b, i):
    if b[i] & 1: return (struct.unpack_from('<I', b, i)[0] >> 1), i + 4
    return (struct.unpack_from('<H', b, i)[0] >> 1), i + 2


# topic offsets expected from the browse links: BrowseFor of topic k = offset of topic k+1
hdrs = [(r[0], struct.unpack_from('<iiiiiii', r[4], 0)) for r in tops]
expect = {}
for k, (pos, h) in enumerate(hdrs):
    if k + 1 < len(hdrs): expect[k + 1] = h[2]
expect[0] = hdrs[1][1][1]
# hypotheses: walk records; at each topic header note the running counter
def run(kind):
    cnt = 0; got = {}; ti = -1; lastblock = 0
    for pos, rt, dl1, dl2, ld1, ld2 in recs:
        blk = pos // DS
        if kind.endswith('blk') and blk != lastblock:
            cnt = blk * 0x8000; lastblock = blk
        if rt == 2:
            ti += 1; got[ti] = cnt
        elif rt in (0x20, 0x23):
            if kind.startswith('len'):
                ts, i = scanlong(ld1, 0); tl, i = scanword(ld1, i); cnt += tl
            elif kind.startswith('dl2'):
                cnt += dl2
    ok = sum(1 for k in expect if got.get(k) == expect[k])
    return ok, len(expect), [(k, got.get(k), expect[k]) for k in sorted(expect) if got.get(k) != expect[k]][:5]
for kind in ('len', 'dl2', 'len_blk', 'dl2_blk'):
    print(kind, run(kind))

print('---- offsets of topics (len_blk rule) and the context maps')
offs = []; cnt = 0; lastblock = 0; topic_of_rec = []; ti = -1
for pos, rt, dl1, dl2, ld1, ld2 in recs:
    blk = pos // DS
    if blk != lastblock: cnt = blk * 0x8000; lastblock = blk
    if rt == 2: ti += 1; offs.append(cnt)
    topic_of_rec.append((ti, cnt))
    if rt in (0x20, 0x23):
        ts, i = scanlong(ld1, 0); tl, i = scanword(ld1, i); cnt += tl
offset_set = set(offs)
struc, pg, leaves = btree(ifile(files['|CONTEXT']))
ctx = []
for q, n in leaves:
    for _ in range(n):
        h, o = struct.unpack_from('<ii', pg, q); ctx.append((h, o)); q += 8
print('|CONTEXT', struc, len(ctx), 'at topic starts:', sum(1 for h, o in ctx if o in offset_set))
print('   not at a start:', [o for h, o in ctx if o not in offset_set][:10])
cm = ifile(files['|CTXOMAP'])
n = struct.unpack_from('<H', cm, 0)[0]
cmap = [struct.unpack_from('<ii', cm, 2 + 8 * i) for i in range(n)]
print('|CTXOMAP', n, 'entries; at topic starts:', sum(1 for m, o in cmap if o in offset_set), cmap[:6])

def offsets(rule):
    res = []; cnt = 0; last = 0
    for pos, rt, dl1, dl2, ld1, ld2 in recs:
        bs = 21 + len(ld1) + len(ld2)
        p = {'start': pos, 'ld2': pos + dl1, 'end': pos + bs - 1, 'ld1': pos + 21}[rule]
        # positions inside a block run 12..DS; a position past the block's data belongs to the next block
        b, o = divmod(p, DS)
        if o >= 12 + len(blocks[b][1]): b += 1
        if b != last: cnt = b * 0x8000; last = b
        if rt == 2: res.append(cnt)
        else:
            ts, i = scanlong(ld1, 0); tl, i = scanword(ld1, i); cnt += tl
    return res
for rule in ('start', 'ld1', 'ld2', 'end'):
    o = offsets(rule); s = set(o)
    browse = sum(1 for k in expect if k < len(o) and o[k] == expect[k])
    print(rule, 'browse', browse, 'context at starts', sum(1 for h, x in ctx if x in s), 'ctxomap', sum(1 for m, x in cmap if x in s))

o = offsets('start')
import bisect
for x in (327680, 458752, 491520, 1835008):
    k = bisect.bisect_right(o, x) - 1
    print(hex(x), 'floor topic', k, 'offset', o[k], 'hdr pos', hex(tops[k][0]), 'block', tops[k][0] // DS, 'title', tops[k][5].split(b'\0')[0],
          '| next topic', o[k + 1], hex(tops[k + 1][0]), tops[k + 1][5].split(b'\0')[0])
    # records of topic k
    idx = next(i for i, r in enumerate(recs) if r[0] == tops[k][0])
    for r in recs[idx: idx + 6]:
        print('     rec at', hex(r[0]), 'block', r[0] // DS, 'type', r[1], 'dl1', r[2], 'dl2', r[3])

print('---- display records of the first topic')
for r in recs[:4]:
    print('type', r[1], 'ld1', r[4].hex(' '))
    print('      ld2', r[5][:200])
tab = next(r for r in recs if r[1] == 0x23)
print('table ld1', tab[4][:80].hex(' ')); print('table ld2', tab[5][:120])
fd = ifile(files['|FONT'])
nf, nd, fo, do = struct.unpack_from('<HHHH', fd, 0)
print('|FONT faces', nf, 'descriptors', nd, 'faceoff', fo, 'descoff', do, 'header', fd[:16].hex(' '))
fsz = (do - fo) // nf
print('face names', [fd[fo + i * fsz: fo + (i + 1) * fsz].split(b'\0')[0] for i in range(nf)])
print('desc0', fd[do:do + 40].hex(' '))

print('---- bytes after TopicLength in display records')
c = Counter()
for r in recs:
    if r[1] != 0x20: continue
    ts, i = scanlong(r[4], 0); tl, i = scanword(r[4], i)
    c[r[4][i:i + 6].hex(' ')] += 1
for k, v in c.most_common(25): print(v, k)

print('---- pictures')
def cword(b, i):
    if b[i] & 1: return (b[i] | (b[i + 1] << 8)) >> 1, i + 2
    return b[i] >> 1, i + 1
def cdword(b, i):
    if b[i] & 1: return struct.unpack_from('<I', b, i)[0] >> 1, i + 4
    return struct.unpack_from('<H', b, i)[0] >> 1, i + 2
kinds = Counter()
for name in sorted((n for n in files if n.startswith('|bm')), key=lambda n: int(n[3:])):
    b = ifile(files[name])
    mg, n = struct.unpack_from('<HH', b, 0)
    offs_ = struct.unpack_from(f'<{n}I', b, 4)
    desc = []
    for po in offs_:
        t, pack = b[po], b[po + 1]; i = po + 2
        if t in (5, 6):
            xdpi, i = cdword(b, i); ydpi, i = cdword(b, i); planes, i = cword(b, i); bits, i = cword(b, i)
            w, i = cdword(b, i); h, i = cdword(b, i); cu, i = cdword(b, i); ci, i = cdword(b, i)
            cs_, i = cdword(b, i); hs, i = cdword(b, i); co, ho = struct.unpack_from('<II', b, i)
            desc.append(f't{t} p{pack} {w}x{h}x{bits} pl{planes} colors{cu} hot{hs}')
        else:
            desc.append(f't{t} p{pack}')
        kinds[(t, pack)] += 1
    print(name, hex(mg), n, desc)
print(kinds)
print('---- font descriptors (attr, halfpoints, family, face, fg, bg)')
for k in range(nd):
    q = do + 11 * k
    a, hp, fam, face = struct.unpack_from('<BBBH', fd, q); fg = fd[q + 5:q + 8].hex(); bg = fd[q + 8:q + 11].hex()
    nm = fd[fo + face * fsz: fo + (face + 1) * fsz].split(b'\0')[0].decode('latin-1')
    print(k, hex(a), hp / 2, fam, nm, fg, bg)

print('---- context hash check against the .CNT')
def ctxhash(name):
    h = 0
    for ch in name.encode('latin-1'):
        if 0x30 <= ch <= 0x39: v = 0x0A if ch == 0x30 else ch - 0x30
        elif 0x41 <= ch <= 0x5A: v = ch - 0x41 + 0x11
        elif 0x61 <= ch <= 0x7A: v = ch - 0x61 + 0x11
        elif ch == 0x5F: v = 0x0D
        elif ch == 0x2E: v = 0x0C
        elif ch == 0x21: v = 0x0B
        else: v = None
        if v is None: return None
        h = (h * 43 + v) & 0xFFFFFFFF
    return h - (1 << 32) if h & 0x80000000 else h
ctxkeys = {h for h, o in ctx}
import os
cntp = os.path.splitext(sys.argv[1])[0] + '.CNT'
names = set()
for line in open(cntp, encoding='latin-1'):
    line = line.strip()
    if line and line[0].isdigit() and '=' in line:
        names.add(line.split('=', 1)[1].split('@')[0].split('>')[0].strip())
found = [n for n in names if ctxhash(n) in ctxkeys]
print(len(names), 'context names in the .CNT;', len(found), 'found in |CONTEXT; missing:', sorted(set(names) - set(found))[:15])

print('---- table headers')
seen = Counter()
for r in recs:
    if r[1] != 0x23: continue
    b = r[4]; ts, i = scanlong(b, 0); tl, i = scanword(b, i)
    nc, tt = b[i], b[i + 1]; i += 2
    mw = None
    if tt in (0, 2): mw = struct.unpack_from('<h', b, i)[0]; i += 2
    cols = [struct.unpack_from('<hh', b, i + 4 * k) for k in range(nc)]; i += 4 * nc
    cells = []
    for _ in range(12):
        col = struct.unpack_from('<h', b, i)[0]; i += 2
        if col == -1: break
        u1 = struct.unpack_from('<H', b, i)[0]; u2 = b[i + 2]; i += 3
        pi = b[i:i + 6]; cells.append((col, hex(u1), hex(u2), pi.hex()))
        # skip this cell's paragraph info and commands crudely: find next 0xff
        bits = struct.unpack_from('<H', b, i + 4)[0]; i += 6
        for f in (1,):
            if bits & 1: _, i = scanlong(b, i)
        for f in (2, 4, 8, 0x10, 0x20, 0x40):
            if bits & f: i += 2 if b[i] & 1 else 1
        if bits & 0x100: i += 3
        if bits & 0x200:
            n = (b[i] >> 1) - 0x40 if not b[i] & 1 else (struct.unpack_from('<H', b, i)[0] >> 1) - 0x4000
            i += 2 if b[i] & 1 else 1
            for _ in range(n):
                x = (b[i] >> 1) if not b[i] & 1 else struct.unpack_from('<H', b, i)[0] >> 1
                i += 2 if b[i] & 1 else 1
                if x & 0x4000: i += 2 if b[i] & 1 else 1
        i = b.index(0xff, i) + 1
    key = (nc, tt, mw, tuple(cols))
    if seen[key] < 1: print('cols', nc, 'type', tt, 'minw', mw, 'cols', cols, 'cells', cells[:5])
    seen[key] += 1
print(len(seen), 'different table layouts')
