"""worldspeed.py [SECONDS]: measure World's map speed in a running shandalar.exe (test use only).

Reads the map's frame counter (0x78cf00, +1 per map frame; g_monster_timer in rlerrr's SDL3 port),
the player's map position (0x5911f8 / 0x5911fc) and World's 33 ms timer count (0x589df0) about every
millisecond, and prints the time each map frame took, how far the player moved, and the timer's
rate. The map loop is meant to run one frame every 60 ms (16.7 a second); the timer, 30.3 ticks a
second. A town, dungeon or dialog pauses the map loop: no frames are counted then."""
import ctypes, subprocess, sys, time

k = ctypes.windll.kernel32
ctypes.windll.winmm.timeBeginPeriod(1)
dur = float(sys.argv[1]) if len(sys.argv) > 1 else 5
out = subprocess.run(['tasklist', '/fi', 'imagename eq shandalar.exe', '/fo', 'csv', '/nh'], capture_output=True, text=True).stdout
if 'shandalar' not in out.lower():
    sys.exit('shandalar.exe is not running')
h = k.OpenProcess(0x0010 | 0x0400, False, int(out.split(',')[1].strip('"')))
v = ctypes.c_int32(); n = ctypes.c_size_t()


def rd(addr):
    k.ReadProcessMemory(h, ctypes.c_void_p(addr), ctypes.byref(v), 4, ctypes.byref(n))
    return v.value


t0, tick0, x0, y0 = time.perf_counter(), rd(0x589df0), rd(0x5911f8), rd(0x5911fc)
last_f, last_t, frames = rd(0x78cf00), None, []
while time.perf_counter() < t0 + dur:
    f = rd(0x78cf00)
    if f != last_f:
        t = time.perf_counter()
        if last_t is not None and f - last_f == 1:
            frames.append((t - last_t) * 1000)
        last_f, last_t = f, t
    time.sleep(0.001)
el = time.perf_counter() - t0
tick1, x1, y1 = rd(0x589df0), rd(0x5911f8), rd(0x5911fc)
if frames:
    s = sorted(frames)
    print(f'{len(s)} map frames timed: median {s[len(s) // 2]:.1f} ms, min {s[0]:.1f}, max {s[-1]:.1f} '
          f'(designed 60 ms); {1000 / (sum(s) / len(s)):.2f} frames/s')
else:
    print('no map frames: the map loop is paused (town, dungeon, dialog or menu)')
print(f'player {x0},{y0} -> {x1},{y1}; 33 ms timer {(tick1 - tick0) / el:.2f} ticks/s (designed 30.30)')
