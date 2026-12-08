"""Disassemble the Lingo bytecode (Lscr chunks) of a Director 5 movie inside a file (a .dxr/.dir,
or a projector EXE that embeds its movies). Names come from the movie's Lnam chunk.
Usage: python -I lingodis.py FILE [HANDLER ...]"""
import re, struct, sys

ONE = {0x01: 'ret', 0x02: 'retfactory', 0x03: 'pushzero', 0x04: 'mul', 0x05: 'add', 0x06: 'sub', 0x07: 'div',
       0x08: 'mod', 0x09: 'inv', 0x0a: 'joinstr', 0x0b: 'joinpadstr', 0x0c: 'lt', 0x0d: 'lteq', 0x0e: 'nteq',
       0x0f: 'eq', 0x10: 'gt', 0x11: 'gteq', 0x12: 'and', 0x13: 'or', 0x14: 'not', 0x15: 'containsstr',
       0x16: 'contains0str', 0x17: 'getchunk', 0x18: 'hilitechunk', 0x19: 'ontospr', 0x1a: 'intospr',
       0x1b: 'getfield', 0x1c: 'starttell', 0x1d: 'endtell', 0x1e: 'pushlist', 0x1f: 'pushproplist', 0x21: 'swap'}
MULTI = {0x41: 'pushint8', 0x42: 'pusharglistnoret', 0x43: 'pusharglist', 0x44: 'pushcons', 0x45: 'pushsymb',
         0x46: 'pushvarref', 0x48: 'getglobal2', 0x49: 'getglobal', 0x4a: 'getprop', 0x4b: 'getparam',
         0x4c: 'getlocal', 0x4e: 'setglobal2', 0x4f: 'setglobal', 0x50: 'setprop', 0x51: 'setparam',
         0x52: 'setlocal', 0x53: 'jmp', 0x54: 'endrepeat', 0x55: 'jmpifz', 0x56: 'localcall', 0x57: 'extcall',
         0x58: 'objcallv4', 0x59: 'put', 0x5a: 'putchunk', 0x5b: 'deletechunk', 0x5c: 'get', 0x5d: 'set',
         0x5f: 'getmovieprop', 0x60: 'setmovieprop', 0x61: 'getobjprop', 0x62: 'setobjprop', 0x63: 'tellcall',
         0x64: 'peek', 0x65: 'pop', 0x66: 'thebuiltin', 0x67: 'objcall', 0x6d: 'pushchunkvarref',
         0x6e: 'pushint16', 0x6f: 'pushint32', 0x70: 'getchainedprop', 0x71: 'pushfloat32',
         0x72: 'gettoplevelprop', 0x73: 'newobj'}
NAMED = {'pushsymb', 'getglobal', 'getglobal2', 'setglobal', 'setglobal2', 'getprop', 'setprop', 'extcall',
         'objcall', 'objcallv4', 'getobjprop', 'setobjprop', 'thebuiltin', 'getchainedprop', 'gettoplevelprop',
         'pushvarref', 'newobj', 'tellcall'}


def lnam(d, p):
    ln = struct.unpack_from('<I', d, p + 4)[0]; b = d[p + 8:p + 8 + ln]
    at, cnt = struct.unpack_from('>HH', b, 16); out, q = [], at
    for _ in range(cnt):
        n = b[q]; out.append(b[q + 1:q + 1 + n].decode('latin-1')); q += 1 + n
    return out


def handlers(d, p, names):
    ln = struct.unpack_from('<I', d, p + 4)[0]; s = d[p + 8:p + 8 + ln]; base = p + 8
    hcount, hoff = struct.unpack_from('>HI', s, 72)
    lcount, loff = struct.unpack_from('>HI', s, 78)
    ldcount, ldoff = struct.unpack_from('>II', s, 84)
    lits = []
    for i in range(lcount):
        typ, off = struct.unpack_from('>II', s, loff + 8 * i)
        if typ == 1:
            n = struct.unpack_from('>I', s, ldoff + off)[0]; lits.append(repr(s[ldoff + off + 4:ldoff + off + 4 + n].rstrip(b'\0').decode('latin-1')))
        elif typ == 4: lits.append(str(off))
        else: lits.append(f'<lit type {typ}>')
    for i in range(hcount):
        r = hoff + 42 * i
        nid, vpos, clen, coff, argc, argoff, locc, locoff = struct.unpack_from('>hHIIHIHI', s, r)
        nm = names[nid] if 0 <= nid < len(names) else f'#{nid}'
        args = [names[x] for x in struct.unpack_from(f'>{argc}h', s, argoff)] if argc else []
        locs = [names[x] for x in struct.unpack_from(f'>{locc}h', s, locoff)] if locc else []
        yield nm, args, locs, base + coff, s[coff:coff + clen], lits


def dis(code, names, lits, filebase, args, locs):
    i = 0
    while i < len(code):
        op = code[i]; at = i
        if op < 0x40:
            txt, i = ONE.get(op, f'op{op:#x}'), i + 1
        else:
            w = 4 if op >= 0xc0 else 2 if op >= 0x80 else 1
            arg = int.from_bytes(code[i + 1:i + 1 + w], 'big', signed=op in (0x41, 0x81, 0xc1) or (op % 0x40) == 0x13); i += 1 + w
            nm = MULTI.get(op % 0x40 + 0x40, f'op{op:#x}')
            if nm in NAMED and 0 <= arg < len(names): txt = f'{nm} {names[arg]}'
            elif nm == 'pushcons': txt = f'pushcons {lits[arg // 8] if arg // 8 < len(lits) else arg}'   # D5: literal index * 8? shown both
            elif nm in ('jmp', 'jmpifz'): txt = f'{nm} -> {at + arg:#x}'
            elif nm == 'endrepeat': txt = f'{nm} -> {at - arg:#x}'
            else: txt = f'{nm} {arg}'
        print(f'    {at:#06x} (file {filebase + at:#x})  {code[at:i].hex(" "):14s} {txt}')


if __name__ == '__main__':
    d = open(sys.argv[1], 'rb').read(); want = {w.lower() for w in sys.argv[2:]}
    lnams = []
    for m in re.finditer(b'manL', d):
        try: lnams.append((m.start(), lnam(d, m.start())))
        except Exception: pass
    for m in re.finditer(b'rcsL', d):
        p = m.start()
        if not lnams: break
        names = min(lnams, key=lambda x: abs(x[0] - p))[1]     # the names chunk of the same movie: the nearest one
        try: hs = list(handlers(d, p, names))
        except Exception: continue
        for nm, args, locs, fb, code, lits in hs:
            if want and nm.lower() not in want: continue
            print(f'on {nm} {", ".join(args)}   -- locals {", ".join(locs)}; code at file {fb:#x}, {len(code)} bytes; literals {lits}')
            dis(code, names, lits, fb, args, locs)
