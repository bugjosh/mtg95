"""Check a MODE1/2352 BIN (optionally inside a zip) and hash its 2048-byte user data.

Usage: python -I checkbin.py <file.zip|file.bin> [--iso out.iso]

For every sector it checks: sync pattern, header address (MSF = sector + 150),
mode byte = 1, the 8 reserved zero bytes, and the EDC checksum.
It prints counts of problems plus MD5/SHA-1 of the user data, which equals the
MD5/SHA-1 of the equivalent .iso file.
"""
import hashlib, sys, zipfile
import numpy as np

SYNC = bytes([0x00] + [0xFF] * 10 + [0x00])

# EDC: CRC-32, reflected polynomial 0xD8018001, init 0, no final xor
_t = np.zeros(256, dtype=np.uint32)
for i in range(256):
    c = i
    for _ in range(8):
        c = (c >> 1) ^ (0xD8018001 if c & 1 else 0)
    _t[i] = c

def bcd(n):
    return ((n // 10) << 4) | (n % 10)

def open_bin(path):
    if path.lower().endswith('.zip'):
        z = zipfile.ZipFile(path)
        name = next(n for n in z.namelist() if n.lower().endswith('.bin'))
        return z.open(name), z.getinfo(name).file_size, name
    import os
    return open(path, 'rb'), os.path.getsize(path), path

def main():
    path = sys.argv[1]
    iso_out = sys.argv[sys.argv.index('--iso') + 1] if '--iso' in sys.argv else None
    fh, size, name = open_bin(path)
    if size % 2352:
        sys.exit(f'{name}: size {size} is not a multiple of 2352')
    total = size // 2352
    md5, sha1 = hashlib.md5(), hashlib.sha1()
    bad = {'sync': 0, 'header': 0, 'mode': 0, 'reserved': 0, 'edc': 0}
    first_bad = []
    out = open(iso_out, 'wb') if iso_out else None
    CH = 4096
    done = 0
    while done < total:
        n = min(CH, total - done)
        buf = fh.read(n * 2352)
        a = np.frombuffer(buf, dtype=np.uint8).reshape(n, 2352)
        user = a[:, 16:2064]
        ub = user.tobytes()
        md5.update(ub); sha1.update(ub)
        if out: out.write(ub)
        # sync
        sync_ok = (a[:, :12] == np.frombuffer(SYNC, dtype=np.uint8)).all(axis=1)
        # header
        lba = np.arange(done, done + n) + 150
        mm, ss, ff = lba // 4500, (lba // 75) % 60, lba % 75
        exp = np.stack([np.vectorize(bcd)(mm), np.vectorize(bcd)(ss), np.vectorize(bcd)(ff)], axis=1).astype(np.uint8)
        hdr_ok = (a[:, 12:15] == exp).all(axis=1)
        mode_ok = a[:, 15] == 1
        res_ok = (a[:, 2068:2076] == 0).all(axis=1)
        # EDC over bytes 0..2063
        crc = np.zeros(n, dtype=np.uint32)
        for j in range(2064):
            crc = _t[(crc ^ a[:, j]) & 0xFF] ^ (crc >> 8)
        stored = a[:, 2064:2068].copy().view('<u4').reshape(n)
        edc_ok = crc == stored
        for k, ok in (('sync', sync_ok), ('header', hdr_ok), ('mode', mode_ok), ('reserved', res_ok), ('edc', edc_ok)):
            nb = int((~ok).sum())
            if nb:
                bad[k] += nb
                if len(first_bad) < 10:
                    first_bad += [(k, done + int(i)) for i in np.nonzero(~ok)[0][:10 - len(first_bad)]]
        done += n
    if out: out.close()
    print(f'{name}')
    print(f'  sectors {total}  ({total * 2048:,} bytes of user data)')
    print('  problems: ' + ', '.join(f'{k}={v}' for k, v in bad.items()) + (f'  first: {first_bad}' if first_bad else ''))
    print(f'  user-data MD5  {md5.hexdigest()}')
    print(f'  user-data SHA1 {sha1.hexdigest()}')

if __name__ == '__main__':
    main()
