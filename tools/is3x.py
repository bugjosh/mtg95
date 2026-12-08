"""List or extract an InstallShield 3 data.z archive (used by the 1997 MTG v1.0 CD).

Usage:
  python -I is3x.py <data.z> --list
  python -I is3x.py <data.z> <outdir> [name ...]   # extract all, or only the named files

7-Zip and unshield cannot open this format. Layout (worked out from the MTG
disc, verified by extracting all 969 files at their recorded sizes):
  header: u16 file count at 0x0C, u32 archive size at 0x12,
          u32 table-of-contents offset at 0x29, u16 directory count at 0x31
  directory entries at the TOC: u16 file_count, u16 entry_size, u16 name_len, name
  file entries follow, in directory order: u8 ?, u16 dir_index, u32 size,
          u32 packed_size, u32 data_offset, u16 DOS date, u16 DOS time, u32 attrs,
          u16 entry_size, u32 ?, u8 name_len, name
Each file is a separate PKWARE DCL "implode" stream (see blast.py).
"""
import os, struct, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from blast import blast

BS = chr(92)

def read_toc(d):
    nfiles = struct.unpack_from('<H', d, 0x0C)[0]
    toc = struct.unpack_from('<I', d, 0x29)[0]
    ndirs = struct.unpack_from('<H', d, 0x31)[0]
    pos, dirs = toc, []
    for _ in range(ndirs):
        cnt, esz, nl = struct.unpack_from('<HHH', d, pos)
        dirs.append(d[pos + 6:pos + 6 + nl].decode('latin1'))
        pos += esz
    files = []
    for _ in range(nfiles):
        di, usz, csz, off, dd, tt, attr, esz = struct.unpack_from('<HIIIHHIH', d, pos + 1)
        nl = d[pos + 29]
        name = d[pos + 30:pos + 30 + nl].decode('latin1')
        date = f'{(dd >> 9) + 1980}-{(dd >> 5) & 15:02d}-{dd & 31:02d}'
        time = f'{tt >> 11:02d}:{(tt >> 5) & 63:02d}:{(tt & 31) * 2:02d}'
        path = (dirs[di] + BS + name) if dirs[di] else name
        files.append(dict(path=path, size=usz, packed=csz, offset=off, date=date, time=time))
        pos += esz
    return files

def main():
    d = open(sys.argv[1], 'rb').read()
    files = read_toc(d)
    if '--list' in sys.argv:
        for f in files:
            print(f"{f['size']:>10}  {f['date']} {f['time']}  {f['path']}")
        print(f'{len(files)} files, {sum(f["size"] for f in files):,} bytes')
        return
    outdir = sys.argv[2]
    wanted = {w.lower() for w in sys.argv[3:]}
    ok = bad = 0
    for f in files:
        base = f['path'].rsplit(BS, 1)[-1].lower()
        if wanted and f['path'].lower() not in wanted and base not in wanted:
            continue
        try:
            data = blast(d[f['offset']:f['offset'] + f['packed']])
        except Exception as e:
            print('FAIL', f['path'], e); bad += 1; continue
        if len(data) != f['size']:
            print('SIZE', f['path'], len(data), 'expected', f['size']); bad += 1; continue
        dst = os.path.join(outdir, *f['path'].split(BS))
        os.makedirs(os.path.dirname(dst) or '.', exist_ok=True)
        with open(dst, 'wb') as o:
            o.write(data)
        ok += 1
    print(f'extracted {ok} files, {bad} problems')

if __name__ == '__main__':
    main()
