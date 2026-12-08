"""hotspot.py EXE [SAMPLES]: sample the busiest thread of a running 32-bit process.
Prints the commonest EIPs and the commonest return addresses into the EXE found on the stack."""
import ctypes, ctypes.wintypes as W, subprocess, sys, time, collections

k = ctypes.windll.kernel32
exe = sys.argv[1]; n = int(sys.argv[2]) if len(sys.argv) > 2 else 300
pid = int(subprocess.run(['tasklist', '/fi', f'imagename eq {exe}', '/fo', 'csv', '/nh'],
                         capture_output=True, text=True).stdout.split(',')[1].strip('"'))


class TE(ctypes.Structure):
    _fields_ = [('dwSize', W.DWORD), ('cntUsage', W.DWORD), ('th32ThreadID', W.DWORD), ('th32OwnerProcessID', W.DWORD),
                ('tpBasePri', W.LONG), ('tpDeltaPri', W.LONG), ('dwFlags', W.DWORD)]


class CTX(ctypes.Structure):
    _fields_ = [('ContextFlags', W.DWORD), ('dr', W.DWORD * 6), ('fs', ctypes.c_byte * 112), ('seg', W.DWORD * 4),
                ('Edi', W.DWORD), ('Esi', W.DWORD), ('Ebx', W.DWORD), ('Edx', W.DWORD), ('Ecx', W.DWORD), ('Eax', W.DWORD),
                ('Ebp', W.DWORD), ('Eip', W.DWORD), ('SegCs', W.DWORD), ('EFlags', W.DWORD), ('Esp', W.DWORD),
                ('SegSs', W.DWORD), ('ext', ctypes.c_byte * 512)]


snap = k.CreateToolhelp32Snapshot(4, 0)
te = TE(); te.dwSize = ctypes.sizeof(TE); tids = []
ok = k.Thread32First(snap, ctypes.byref(te))
while ok:
    if te.th32OwnerProcessID == pid: tids.append(te.th32ThreadID)
    ok = k.Thread32Next(snap, ctypes.byref(te))
k.CloseHandle(snap)


def ttime(h):
    a, b, c, d = W.FILETIME(), W.FILETIME(), W.FILETIME(), W.FILETIME()
    k.GetThreadTimes(h, ctypes.byref(a), ctypes.byref(b), ctypes.byref(c), ctypes.byref(d))
    return (c.dwHighDateTime << 32 | c.dwLowDateTime) + (d.dwHighDateTime << 32 | d.dwLowDateTime)


hs = {t: k.OpenThread(0x0002 | 0x0008 | 0x0040, False, t) for t in tids}   # suspend/resume, get context, query
t0 = {t: ttime(h) for t, h in hs.items()}; time.sleep(1); t1 = {t: ttime(h) for t, h in hs.items()}
tid = max(tids, key=lambda t: t1[t] - t0[t]); h = hs[tid]
print(f'pid {pid}: busiest thread {tid} ({(t1[tid] - t0[tid]) / 1e5:.0f}% of a core in the last second)')
ph = k.OpenProcess(0x0010 | 0x0400, False, pid)
eips = collections.Counter(); rets = collections.Counter()
lo, hi = 0x400000, 0xA00000
for i in range(n):
    k.Wow64SuspendThread(h)
    c = CTX(); c.ContextFlags = 0x10001 | 0x10002
    if k.Wow64GetThreadContext(h, ctypes.byref(c)):
        eips[c.Eip] += 1
        chain = []; ebp = c.Ebp; fr = (W.DWORD * 2)(); got = ctypes.c_size_t()
        for _ in range(14):                       # EBP chain: [ebp] = caller's ebp, [ebp+4] = return address
            if not ebp or not k.ReadProcessMemory(ph, ctypes.c_void_p(ebp), fr, 8, ctypes.byref(got)): break
            chain.append(fr[1])
            if fr[0] <= ebp: break
            ebp = fr[0]
        rets[tuple(chain)] += 1
    k.ResumeThread(h)
    time.sleep(0.01)
print('EIP:', ', '.join(f'{e:#x} x{c}' for e, c in eips.most_common(12)))
print('return addresses along the EBP chain, innermost first:')
for s, c in rets.most_common(8): print(f'  x{c}: ' + ' '.join(f'{v:#x}' for v in s))
