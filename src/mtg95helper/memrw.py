"""memrw.py EXE ADDR [VALUE]: read (or write) a 32-bit value in a running process (test use only)"""
import ctypes, ctypes.wintypes as W, subprocess, sys

k = ctypes.windll.kernel32
exe, addr = sys.argv[1], int(sys.argv[2], 0)
pid = int(subprocess.run(['tasklist', '/fi', f'imagename eq {exe}', '/fo', 'csv', '/nh'],
                         capture_output=True, text=True).stdout.split(',')[1].strip('"'))
h = k.OpenProcess(0x0010 | 0x0020 | 0x0008 | 0x0400, False, pid)
v = ctypes.c_int32(); n = ctypes.c_size_t()
if len(sys.argv) > 3:
    v.value = int(sys.argv[3], 0)
    ok = k.WriteProcessMemory(h, ctypes.c_void_p(addr), ctypes.byref(v), 4, ctypes.byref(n))
    print(f'wrote {v.value} at {addr:#x}' if ok else f'write failed ({k.GetLastError()})')
k.ReadProcessMemory(h, ctypes.c_void_p(addr), ctypes.byref(v), 4, ctypes.byref(n))
print(f'{addr:#x} = {v.value}')
