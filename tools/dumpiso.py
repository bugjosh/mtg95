"""Dump a data CD to an ISO image by reading 2048-byte user-data sectors.

Usage: python -I dumpiso.py D: out.iso
Reads the whole of track 1 (from the TOC), retries bad sectors one by one,
and prints the sector count, any unreadable sectors, MD5 and SHA-1.
"""
import ctypes, ctypes.wintypes as wt, hashlib, struct, sys, time

drive, out_path = sys.argv[1].rstrip(':\\/'), sys.argv[2]
k32 = ctypes.WinDLL('kernel32', use_last_error=True)
k32.CreateFileW.restype = wt.HANDLE
k32.CreateFileW.argtypes = [wt.LPCWSTR, wt.DWORD, wt.DWORD, wt.LPVOID, wt.DWORD, wt.DWORD, wt.HANDLE]
k32.DeviceIoControl.argtypes = [wt.HANDLE, wt.DWORD, wt.LPVOID, wt.DWORD, wt.LPVOID, wt.DWORD,
                                ctypes.POINTER(wt.DWORD), wt.LPVOID]
k32.ReadFile.argtypes = [wt.HANDLE, wt.LPVOID, wt.DWORD, ctypes.POINTER(wt.DWORD), wt.LPVOID]
k32.SetFilePointerEx.argtypes = [wt.HANDLE, ctypes.c_longlong, ctypes.POINTER(ctypes.c_longlong), wt.DWORD]

BS = chr(92)
path = BS + BS + '.' + BS + drive + ':'
h = k32.CreateFileW(path, 0x80000000, 3, None, 3, 0x20000000, None)  # GENERIC_READ, NO_BUFFERING
if h in (None, wt.HANDLE(-1).value):
    sys.exit(f'cannot open {path}: error {ctypes.get_last_error()}')

def ioctl(code, outsize):
    out = ctypes.create_string_buffer(outsize); n = wt.DWORD()
    ok = k32.DeviceIoControl(h, code, None, 0, out, outsize, ctypes.byref(n), None)
    return out.raw[:n.value] if ok else None

ioctl(0x00090083, 0)  # FSCTL_ALLOW_EXTENDED_DASD_IO: allow reads past the file system's end
toc = ioctl(0x24000, 804)  # IOCTL_CDROM_READ_TOC
first, last = toc[2], toc[3]
def lba(i):
    m, s, f = toc[4 + i * 8 + 5: 4 + i * 8 + 8]
    return (m * 60 + s) * 75 + f - 150
track_end = lba(1)  # start of track 2 or lead-out
print(f'track 1: sectors 0..{track_end - 1} ({track_end} sectors, {track_end * 2048:,} bytes)', flush=True)

CH = 32
buf = ctypes.create_string_buffer(CH * 2048 + 4096)
base = (ctypes.addressof(buf) + 4095) & ~4095  # sector-aligned buffer for unbuffered I/O
def read(sector, count):
    k32.SetFilePointerEx(h, sector * 2048, None, 0)
    n = wt.DWORD()
    ok = k32.ReadFile(h, base, count * 2048, ctypes.byref(n), None)
    if not ok or n.value != count * 2048:
        return None
    return ctypes.string_at(base, count * 2048)

md5, sha1 = hashlib.md5(), hashlib.sha1()
bad = []
t0 = time.time()
with open(out_path, 'wb') as out:
    s = 0
    while s < track_end:
        n = min(CH, track_end - s)
        data = read(s, n)
        if data is None:  # retry sector by sector, up to 5 tries each
            parts = []
            for i in range(n):
                d = None
                for _ in range(5):
                    d = read(s + i, 1)
                    if d is not None: break
                if d is None:
                    bad.append(s + i); d = bytes(2048)
                parts.append(d)
            data = b''.join(parts)
        out.write(data); md5.update(data); sha1.update(data)
        s += n
        if s % 16384 < CH:
            el = time.time() - t0
            print(f'  {s:7d}/{track_end} sectors  {s * 2048 / el / 1e6:5.1f} MB/s', flush=True)

print(f'done in {time.time() - t0:.0f}s')
print(f'unreadable sectors: {len(bad)}' + (f'  first few: {bad[:20]}' if bad else ''))
print(f'MD5  {md5.hexdigest()}')
print(f'SHA1 {sha1.hexdigest()}')
