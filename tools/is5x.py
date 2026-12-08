"""Extract a single-volume InstallShield 5 (1997-98) data1.cab, old compression.

Usage: python -I is5x.py <data1.cab> <outdir> [--list]

Written because unshield 1.6.2 treats flag bit 2 as "obfuscated" on these
cabinets and garbles the data (the Duels of the Planeswalkers cab sets that bit
on files that are not obfuscated). Layout follows unshield's reader for
major version <= 5: header 'ISc(' + cab descriptor; file table of u32 offsets
(directories first, then files); file descriptors with name, directory index,
flags, sizes and an absolute data offset. Data is raw-deflate chunks, each
ending with the sync-flush marker 00 00 FF FF.
"""
import os, struct, sys, zlib

BS = chr(92)
END = b'\x00\x00\xff\xff'
F_SPLIT, F_OBF, F_COMP, F_INVALID = 1, 2, 4, 8

def cstr(buf, off):
    e = buf.index(b'\x00', off)
    return buf[off:e].decode('latin1')

def parse(cab):
    sig, ver, volinfo, cd_off, cd_size = struct.unpack_from('<4sIIII', cab, 0)
    assert sig == b'ISc(', 'not an InstallShield cabinet'
    cd = cd_off
    ft_off = struct.unpack_from('<I', cab, cd + 0x0c)[0]
    dir_count = struct.unpack_from('<I', cab, cd + 0x1c)[0]
    file_count = struct.unpack_from('<I', cab, cd + 0x28)[0]
    base = cd + ft_off
    table = struct.unpack_from(f'<{dir_count + file_count}I', cab, base)
    dirs = [cstr(cab, base + table[i]) for i in range(dir_count)]
    files = []
    for i in range(file_count):
        p = base + table[dir_count + i]
        name_off, dir_idx, flags, exp, comp = struct.unpack_from('<IIHII', cab, p)
        data_off = struct.unpack_from('<I', cab, p + 18 + 0x14)[0]
        if flags & F_INVALID or dir_idx >= dir_count:
            files.append(None); continue
        files.append(dict(index=i, name=cstr(cab, base + name_off), dir=dirs[dir_idx],
                          flags=flags, size=exp, csize=comp, offset=data_off))
    # file groups: name, first/last file index
    groups = []
    offs = struct.unpack_from('<71I', cab, cd + 0x3e)
    seen = set()
    for o in offs:
        while o and o not in seen:
            seen.add(o)
            name_o, desc_o, nxt = struct.unpack_from('<III', cab, cd + o)
            p = cd + desc_o
            gname = cstr(cab, cd + struct.unpack_from('<I', cab, p)[0])
            first, last = struct.unpack_from('<II', cab, p + 4 + 0x48)
            groups.append((gname, first, last))
            o = nxt
    return dirs, files, groups

def inflate(data):
    out = bytearray(); p = 0
    while p < len(data):
        m = data.find(END, p)
        end = len(data) if m < 0 else m + len(END)
        out += zlib.decompressobj(-15).decompress(data[p:end])
        p = end
    return bytes(out)

def main():
    cab_path, outdir = sys.argv[1], sys.argv[2]
    cab = open(cab_path, 'rb').read()
    dirs, files, groups = parse(cab)
    group_of = {}
    for g, a, b in groups:
        for i in range(a, b + 1):
            group_of.setdefault(i, g)
    ok = bad = 0
    for f in files:
        if f is None: continue
        rel = BS.join(x for x in (group_of.get(f['index'], '_nogroup'), f['dir'], f['name']) if x)
        if '--list' in sys.argv:
            print(f"{f['size']:>10} {f['flags']:#06x} {rel}"); continue
        raw = cab[f['offset']:f['offset'] + f['csize']]
        try:
            data = inflate(raw) if f['flags'] & F_COMP else raw
        except zlib.error as e:
            print('FAIL', rel, e); bad += 1; continue
        if len(data) != f['size']:
            print('SIZE', rel, len(data), 'expected', f['size']); bad += 1; continue
        dst = os.path.join(outdir, *rel.split(BS))
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        open(dst, 'wb').write(data); ok += 1
    if '--list' not in sys.argv:
        print(f'groups: {[g for g, _, _ in groups]}')
        print(f'extracted {ok} files, {bad} problems')

if __name__ == '__main__':
    main()
