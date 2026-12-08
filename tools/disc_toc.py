"""Print the table of contents and session info of a CD in a Windows drive.

Usage: python -I disc_toc.py D:

Windows' CDROM_TOC TRACK_DATA packs Control in the LOW nibble and Adr in the
high nibble of byte 1 (MSVC bitfields fill from the low bit). Control bit 2
(value 4) set means a data track.
"""
import ctypes, ctypes.wintypes as wt, struct, sys

drive = sys.argv[1].rstrip(':' + chr(92) + '/')
k32 = ctypes.WinDLL('kernel32', use_last_error=True)
k32.CreateFileW.restype = wt.HANDLE
k32.CreateFileW.argtypes = [wt.LPCWSTR, wt.DWORD, wt.DWORD, wt.LPVOID, wt.DWORD, wt.DWORD, wt.HANDLE]
k32.DeviceIoControl.argtypes = [wt.HANDLE, wt.DWORD, wt.LPVOID, wt.DWORD, wt.LPVOID, wt.DWORD,
                                ctypes.POINTER(wt.DWORD), wt.LPVOID]
path = chr(92) * 2 + '.' + chr(92) + drive + ':'
h = k32.CreateFileW(path, 0x80000000, 3, None, 3, 0, None)
if h in (None, wt.HANDLE(-1).value):
    sys.exit(f'cannot open {path}: error {ctypes.get_last_error()}')

def ioctl(code, outsize):
    out = ctypes.create_string_buffer(outsize); n = wt.DWORD()
    ok = k32.DeviceIoControl(h, code, None, 0, out, outsize, ctypes.byref(n), None)
    return out.raw[:n.value] if ok else None

toc = ioctl(0x24000, 804)  # IOCTL_CDROM_READ_TOC
if toc is None:
    sys.exit(f'READ_TOC failed: error {ctypes.get_last_error()}')
first, last = toc[2], toc[3]
entries = []
for i in range(last - first + 2):
    e = toc[4 + i * 8: 12 + i * 8]
    control, tno = e[1] & 0x0F, e[2]
    m, s, f = e[5], e[6], e[7]
    entries.append((tno, control, (m * 60 + s) * 75 + f - 150))
print(f'tracks {first}-{last}')
for i, (tno, control, lba) in enumerate(entries):
    if tno == 0xAA:
        print(f'  lead-out at LBA {lba}  ({lba / 75 / 60:.2f} min)')
    else:
        length = entries[i + 1][2] - lba
        kind = 'DATA ' if control & 4 else 'AUDIO'
        print(f'  track {tno:2d} {kind} LBA {lba:7d}  {length} sectors ({length / 75 / 60:.2f} min)')
sess = ioctl(0x24038, 12)  # IOCTL_CDROM_GET_LAST_SESSION
if sess:
    print(f'sessions: first {sess[2]}, last {sess[3]}')
