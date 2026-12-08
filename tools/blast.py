# PKWARE DCL "implode" decoder, a port of zlib contrib/blast.c (Mark Adler)
LITLEN = [11,124,8,7,28,7,188,13,76,4,10,8,12,10,12,10,8,23,8,9,7,6,7,8,7,6,55,8,23,24,12,11,7,9,11,12,6,7,22,5,
          7,24,6,11,9,6,7,22,7,11,38,7,9,8,25,11,8,11,9,12,8,12,5,38,5,38,5,11,7,5,6,21,6,10,53,8,7,24,10,27,
          44,253,253,253,252,252,252,13,12,45,12,45,12,61,12,45,44,173]
LENLEN = [2,35,36,53,38,23]
DISTLEN = [2,20,53,230,247,151,248]
BASE = [3,2,4,5,6,7,8,9,10,12,16,24,40,72,136,264]
EXTRA = [0,0,0,0,0,0,0,0,1,2,3,4,5,6,7,8]

def construct(rep):
    lengths = []
    for b in rep:
        lengths += [b & 15] * ((b >> 4) + 1)
    count = [0] * 14
    for l in lengths: count[l] += 1
    offs = [0] * 14
    for l in range(1, 13): offs[l + 1] = offs[l] + count[l]
    sym = [0] * len(lengths)
    for s, l in enumerate(lengths):
        if l: sym[offs[l]] = s; offs[l] += 1
    return count, sym

LIT, LEN, DIST = construct(LITLEN), construct(LENLEN), construct(DISTLEN)

class Bits:
    def __init__(self, data, pos=0): self.d, self.p, self.buf, self.cnt = data, pos, 0, 0
    def need(self, n):
        v = self.buf
        while self.cnt < n:
            if self.p >= len(self.d): raise EOFError('ran out of input')
            v |= self.d[self.p] << self.cnt; self.p += 1; self.cnt += 8
        self.buf = v >> n; self.cnt -= n
        return v & ((1 << n) - 1)
    def decode(self, h):
        count, sym = h
        code = first = index = 0
        for l in range(1, 14):
            code |= self.need(1) ^ 1
            c = count[l]
            if code < first + c: return sym[index + code - first]
            index += c; first += c; first <<= 1; code <<= 1
        raise ValueError('bad code')

def blast(data):
    b = Bits(data)
    lit, dct = b.need(8), b.need(8)
    if lit > 1 or not 4 <= dct <= 6: raise ValueError(f'bad header {lit} {dct}')
    out = bytearray()
    while True:
        if b.need(1):
            s = b.decode(LEN); ln = BASE[s] + b.need(EXTRA[s])
            if ln == 519: break
            sh = 2 if ln == 2 else dct
            dist = (b.decode(DIST) << sh) + b.need(sh) + 1
            if dist > len(out): raise ValueError('distance too far')
            for _ in range(ln): out.append(out[-dist])
        else:
            out.append(b.decode(LIT) if lit else b.need(8))
    return bytes(out)
