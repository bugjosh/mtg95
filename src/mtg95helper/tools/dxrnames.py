"""Rename Lingo names in a Director 5 movie (little-endian RIFX 'XFIR' .dxr/.dir): the movie's
names chunk (Lnam) is rewritten at the end of the file and the memory map points to it; the
scripts refer to names by number, so every use of a renamed name changes.
Usage: python -I dxrnames.py IN OUT OLD=NEW [OLD=NEW ...]"""
import struct, sys


def rename(d, renames):
    d = bytearray(d)
    if d[:4] != b'XFIR' or d[12:16] != b'pami':
        raise ValueError('not a little-endian Director movie')
    mmap_off = struct.unpack_from('<I', d, 24)[0]
    hl, el, cmax, cused = struct.unpack_from('<HHII', d, mmap_off + 8)
    for i in range(cused):
        e = mmap_off + 8 + hl + i * el
        fcc, ln, off = struct.unpack_from('<4sII', d, e)
        if fcc == b'manL':
            break
    else:
        raise ValueError('no names chunk')
    body = bytes(d[off + 8: off + 8 + ln])
    names_at, count = struct.unpack_from('>HH', body, 16)
    names, p = [], names_at
    for _ in range(count):
        n = body[p]; names.append(body[p + 1: p + 1 + n].decode('latin-1')); p += 1 + n
    done = {}
    for i, nm in enumerate(names):
        for old, new in renames.items():
            if nm.lower() == old.lower():
                names[i] = new; done[old] = i
    missing = [o for o in renames if o not in done]
    if missing:
        raise ValueError(f'names not found: {missing}')
    out = bytearray(body[:names_at])
    for nm in names:
        b = nm.encode('latin-1'); out += bytes([len(b)]) + b
    struct.pack_into('>II', out, 8, len(out), len(out))
    new_off = len(d) + (len(d) & 1)
    d += b'\0' * (new_off - len(d))
    d += b'manL' + struct.pack('<I', len(out)) + out
    if len(out) & 1:
        d += b'\0'
    struct.pack_into('<II', d, e + 4, len(out), new_off)
    struct.pack_into('<I', d, 4, len(d) - 8)
    return bytes(d), done


if __name__ == '__main__':
    src, dst = sys.argv[1:3]
    ren = dict(a.split('=', 1) for a in sys.argv[3:])
    out, done = rename(open(src, 'rb').read(), ren)
    open(dst, 'wb').write(out)
    print(f'{dst}: renamed', ', '.join(f'{o} -> {ren[o]} (name {i})' for o, i in done.items()))
