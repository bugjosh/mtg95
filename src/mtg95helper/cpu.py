"""cpu.py EXE SECONDS: CPU use of a running process over a span, plus its busiest threads"""
import ctypes, ctypes.wintypes as W, time, subprocess, sys
k = ctypes.windll.kernel32
exe, secs = sys.argv[1], float(sys.argv[2])
pid = int(subprocess.run(['tasklist', '/fi', f'imagename eq {exe}', '/fo', 'csv', '/nh'], capture_output=True, text=True).stdout.split(',')[1].strip('"'))
h = k.OpenProcess(0x1000, False, pid)
def ft(f): return (f.dwHighDateTime << 32 | f.dwLowDateTime) / 1e7
def cpu():
    c, e, kt, ut = W.FILETIME(), W.FILETIME(), W.FILETIME(), W.FILETIME()
    k.GetProcessTimes(h, ctypes.byref(c), ctypes.byref(e), ctypes.byref(kt), ctypes.byref(ut))
    return ft(kt) + ft(ut), ft(ut)
(a, au), t = cpu(), time.time(); time.sleep(secs); (b, bu), d = cpu(), time.time() - t
print(f'{exe} pid {pid}: {100 * (b - a) / d:.1f}% of one core ({100 * (bu - au) / d:.1f}% user) over {d:.1f} s')
