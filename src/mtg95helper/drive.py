"""Drive the test install for self-testing: launch, list windows, screenshot, click, press keys.
All window coordinates are the game's (DPI-unaware, logical) coordinates; clicks are in the
client coordinates of the chosen game window.

  python -I drive.py launch [EXE] [ARGS]  start the game through Explorer (default MAGIC.EXE)
  python -I drive.py win                  list the game's visible top-level windows
  python -I drive.py shot OUT.png [wide|full]  client area of the main window (pixels = click coords)
  python -I drive.py click X Y [real] [title-substring]
                                          left click; posted messages unless 'real' (moves the mouse)
  python -I drive.py rclick X Y [real] [title-substring]   the same with the right button
                                          ('nofocus' in place of 'real': a real click that leaves focus alone,
                                          for picking an item in an open popup menu)
  python -I drive.py dclick X Y [title-substring]   posted left double-click
  python -I drive.py key NAME [real]      press a key (ESC, RETURN, SPACE, UP, DOWN, LEFT, RIGHT, A..Z, 0..9)
  python -I drive.py dragto X1 Y1 X2 Y2 [title]  real-mouse drag between two client points
  python -I drive.py button TEXT             press a dialog push button by its text (BM_CLICK)
  python -I drive.py drag X Y DX DY       drag the main window by its title bar (real mouse)
  python -I drive.py kill                 end all game processes
  python -I drive.py log [N]              last N lines of mtg95.log
"""
import ctypes, ctypes.wintypes as W, os, subprocess, sys, time

# the test install's Program folder: MTG95_GAME, or test_install next to the src folder
GAME = os.environ.get('MTG95_GAME') or os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'test_install', 'Program'))
NAMES = ('magic.exe', 'magic_ab.exe', 'shandalar.exe', 'facemaker.exe', 'manalink.exe', 'deck.exe', 'duel.exe', 'tutorial.exe')
u = ctypes.WinDLL('user32', use_last_error=True)
k = ctypes.WinDLL('kernel32', use_last_error=True)
u.SetThreadDpiAwarenessContext.restype = ctypes.c_void_p
u.SetThreadDpiAwarenessContext.argtypes = [ctypes.c_void_p]
UNAWARE, PMV2 = ctypes.c_void_p(-1), ctypes.c_void_p(-4)
u.SetThreadDpiAwarenessContext(PMV2)
PHYS_W = u.GetSystemMetrics(0)
u.SetThreadDpiAwarenessContext(UNAWARE)
LOG_W = u.GetSystemMetrics(0)
SCALE = PHYS_W / LOG_W

u.PostMessageW.argtypes = [W.HWND, W.UINT, W.WPARAM, W.LPARAM]
u.ChildWindowFromPointEx.argtypes = [W.HWND, W.POINT, W.UINT]
u.ChildWindowFromPointEx.restype = W.HWND
EnumProc = ctypes.WINFUNCTYPE(W.BOOL, W.HWND, W.LPARAM)


def proc_name(pid):
    h = k.OpenProcess(0x1000, False, pid)
    if not h:
        return '?'
    buf = ctypes.create_unicode_buffer(512); n = W.DWORD(512)
    k.QueryFullProcessImageNameW(h, 0, buf, ctypes.byref(n)); k.CloseHandle(h)
    return os.path.basename(buf.value).lower()


def text(h, cls=False):
    b = ctypes.create_unicode_buffer(256)
    (u.GetClassNameW if cls else u.GetWindowTextW)(h, b, 256)
    return b.value


def rect(h):
    r = W.RECT(); u.GetWindowRect(h, ctypes.byref(r)); return r


def windows(visible_only=True):
    out = []
    def cb(h, l):
        pid = W.DWORD(); u.GetWindowThreadProcessId(h, ctypes.byref(pid))
        if (not visible_only or u.IsWindowVisible(h)):
            n = proc_name(pid.value)
            if n in NAMES:
                out.append((h, pid.value, n))
        return True
    u.EnumWindows(EnumProc(cb), 0)
    return out


def print_window(h):
    """(image, frame): the window's own pixels via PrintWindow (PW_RENDERFULLCONTENT), cropped to its
    visible frame (DWM bounds), in physical pixels. Other windows on top of it never appear."""
    from PIL import Image
    g = ctypes.windll.gdi32
    for f, res, args in ((u.GetDC, ctypes.c_void_p, [W.HWND]), (u.ReleaseDC, ctypes.c_int, [W.HWND, ctypes.c_void_p]),
                         (u.PrintWindow, W.BOOL, [W.HWND, ctypes.c_void_p, W.UINT]),
                         (g.CreateCompatibleDC, ctypes.c_void_p, [ctypes.c_void_p]),
                         (g.CreateCompatibleBitmap, ctypes.c_void_p, [ctypes.c_void_p, ctypes.c_int, ctypes.c_int]),
                         (g.SelectObject, ctypes.c_void_p, [ctypes.c_void_p, ctypes.c_void_p]),
                         (g.GetDIBits, ctypes.c_int, [ctypes.c_void_p, ctypes.c_void_p, W.UINT, W.UINT, ctypes.c_void_p, ctypes.c_void_p, W.UINT]),
                         (g.DeleteObject, W.BOOL, [ctypes.c_void_p]), (g.DeleteDC, W.BOOL, [ctypes.c_void_p])):
        f.restype, f.argtypes = res, args
    old = u.SetThreadDpiAwarenessContext(PMV2)
    try:
        r = W.RECT(); u.GetWindowRect(h, ctypes.byref(r))
        fr = W.RECT()
        if ctypes.windll.dwmapi.DwmGetWindowAttribute(h, 9, ctypes.byref(fr), ctypes.sizeof(fr)) != 0:   # extended frame bounds
            fr = r
        w, ht = r.right - r.left, r.bottom - r.top
        if w <= 0 or ht <= 0:
            return None, fr
        # a DPI-unaware window (the game's) prints at its own, unscaled size: print it at that size and
        # scale the image up to the window's size on screen
        u.GetDpiForWindow.restype, u.GetDpiForWindow.argtypes = W.UINT, [W.HWND]
        unaware = SCALE != 1 and u.GetDpiForWindow(h) == 96
        if unaware:
            u.SetThreadDpiAwarenessContext(UNAWARE)
            lr = W.RECT(); u.GetWindowRect(h, ctypes.byref(lr)); w, ht = lr.right - lr.left, lr.bottom - lr.top
        sdc = u.GetDC(None); mdc = g.CreateCompatibleDC(sdc); bmp = g.CreateCompatibleBitmap(sdc, w, ht)
        g.SelectObject(mdc, bmp)
        u.PrintWindow(h, mdc, 2)
        bmi = (ctypes.c_uint32 * 16)(40, w, (-ht) & 0xffffffff, 1 | (32 << 16))   # BITMAPINFOHEADER, top-down 32 bpp
        buf = ctypes.create_string_buffer(w * ht * 4)
        g.GetDIBits(mdc, bmp, 0, ht, buf, bmi, 0)
        g.DeleteObject(bmp); g.DeleteDC(mdc); u.ReleaseDC(None, sdc)
        img = Image.frombuffer('RGB', (w, ht), buf, 'raw', 'BGRX', 0, 1)
        if unaware:
            img = img.resize((r.right - r.left, r.bottom - r.top))
        return img.crop((fr.left - r.left, fr.top - r.top, fr.right - r.left, fr.bottom - r.top)), fr
    finally:
        u.SetThreadDpiAwarenessContext(old)


def compose(box, hwnds=None):
    """The game's own windows (or the given ones, topmost first), drawn bottom-up onto a black image of
    the physical-pixel box (l, t, r, b). Only these windows are drawn: nothing else on the screen."""
    from PIL import Image
    l, t, rr, b = box
    canvas = Image.new('RGB', (rr - l, b - t))
    for h in reversed(hwnds if hwnds is not None else [h for h, _, _ in windows()]):
        img, fr = print_window(h)
        if img and fr.right > l and fr.left < rr and fr.bottom > t and fr.top < b:
            canvas.paste(img, (fr.left - l, fr.top - t))
    return canvas


def main_window(title=None):
    best = None
    for h, pid, n in windows():
        if title and title.lower() not in text(h).lower() and title.lower() not in text(h, True).lower():
            continue
        c = W.RECT(); u.GetClientRect(h, ctypes.byref(c)); a = c.right * c.bottom
        if not best or a > best[0]:
            best = (a, h)
    return best[1] if best else None


def cmd_win():
    for h, pid, n in windows():
        r = rect(h); c = W.RECT(); u.GetClientRect(h, ctypes.byref(c))
        o = W.POINT(0, 0); u.ClientToScreen(h, ctypes.byref(o))
        st = u.GetWindowLongW(h, -16) & 0xffffffff; ex = u.GetWindowLongW(h, -20) & 0xffffffff
        print(f'{n:14s} pid {pid:6d} hwnd {h:#x} class {text(h, True)!r} title {text(h)!r}\n'
              f'      window {r.left},{r.top} {r.right - r.left}x{r.bottom - r.top}  client at {o.x},{o.y} '
              f'{c.right}x{c.bottom}  style {st:08x} ex {ex:08x}{"  TOPMOST" if ex & 8 else ""}')
    print(f'screen (logical) {LOG_W}x{u.GetSystemMetrics(1)}, scale {SCALE}')


def cmd_shot(out, mode=''):
    """default: exactly the main window's client area, so image pixels = client coordinates;
    wide: everything around the game's windows (to see dialogs outside it); full: the whole screen.
    Only the game's own windows are drawn (PrintWindow, on black): never anything else on the screen."""
    if mode == 'full':
        img = compose((0, 0, PHYS_W, int(u.GetSystemMetrics(1) * SCALE)))
        img = img.resize((img.width // 3, img.height // 3))
    else:
        if mode == 'wide':
            rs = [rect(h) for h, _, _ in windows()]
            l = max(0, min(r.left for r in rs) - 40); t = max(0, min(r.top for r in rs) - 40)
            rr = max(r.right for r in rs) + 40; b = max(r.bottom for r in rs) + 40
        else:
            h = main_window(); c = W.RECT(); u.GetClientRect(h, ctypes.byref(c))
            o = W.POINT(0, 0); u.ClientToScreen(h, ctypes.byref(o))
            l, t, rr, b = o.x, o.y, o.x + c.right, o.y + c.bottom
        img = compose((int(l * SCALE), int(t * SCALE), int(rr * SCALE), int(b * SCALE)))
        img = img.resize((rr - l, b - t))
        print(f'area logical {l},{t}-{rr},{b}')
    img.save(out)
    print(f'saved {out} {img.width}x{img.height}')


def deepest(h, x, y):
    pt = W.POINT(x, y)
    while True:
        c = u.ChildWindowFromPointEx(h, pt, 1 | 2)   # skip invisible, disabled
        if not c or c == h:
            return h, pt.x, pt.y
        p = W.POINT(pt.x, pt.y)
        u.MapWindowPoints(h, c, ctypes.byref(p), 1)
        h, pt = c, p


def cmd_click(x, y, real=False, title=None, right=False, focus=True, double=False):
    h = main_window(title)
    if not h:
        sys.exit('no game window')
    if real:
        p = W.POINT(x, y); u.ClientToScreen(h, ctypes.byref(p))
        if focus:                             # 'nofocus': leave an open popup menu alone
            u.SetForegroundWindow(h); time.sleep(0.1)
        u.SetCursorPos(p.x, p.y); time.sleep(0.15)
        dn, up = (8, 16) if right else (2, 4)
        u.mouse_event(dn, 0, 0, 0, 0); time.sleep(0.08); u.mouse_event(up, 0, 0, 0, 0)
        print(f'real click at client {x},{y} = screen {p.x},{p.y} in {text(h)!r}')
        return
    sp = W.POINT(x, y); u.ClientToScreen(h, ctypes.byref(sp))
    u.WindowFromPoint.argtypes = [W.POINT]; u.WindowFromPoint.restype = W.HWND
    t = u.WindowFromPoint(sp)                 # topmost window there (a dialog over the game, a control)
    pid = W.DWORD(); u.GetWindowThreadProcessId(t, ctypes.byref(pid))
    if not t or proc_name(pid.value) not in NAMES:
        t = h
    cp = W.POINT(sp.x, sp.y); u.ScreenToClient(t, ctypes.byref(cp))
    t, cx, cy = deepest(t, cp.x, cp.y)
    lp = (cy << 16) | (cx & 0xffff)
    u.PostMessageW(t, 0x200, 0, lp); time.sleep(0.05)
    dn, up, mk = (0x204, 0x205, 2) if right else (0x201, 0x202, 1)
    u.PostMessageW(t, dn, mk, lp); time.sleep(0.08)
    u.PostMessageW(t, up, 0, lp)
    if double:                                # the second click of a double-click arrives as WM_xBUTTONDBLCLK
        time.sleep(0.05); u.PostMessageW(t, dn + 2, mk, lp); time.sleep(0.05); u.PostMessageW(t, up, 0, lp)
    print(f'posted click at {cx},{cy} to {t:#x} class {text(t, True)!r}')


VK = {'ESC': 0x1B, 'RETURN': 0x0D, 'ENTER': 0x0D, 'SPACE': 0x20, 'UP': 0x26, 'DOWN': 0x28, 'LEFT': 0x25,
      'RIGHT': 0x27, 'TAB': 0x09, 'F1': 0x70, 'F2': 0x71, 'F3': 0x72}


def cmd_key(name, real=False, title=None):
    vk = VK.get(name.upper(), ord(name.upper()[0]) if len(name) == 1 else None)
    h = main_window(title)
    if real:
        if h:
            u.SetForegroundWindow(h); time.sleep(0.1)
        u.keybd_event(vk, 0, 0, 0); time.sleep(0.08); u.keybd_event(vk, 0, 2, 0)
        print(f'real key {name}')
        return
    sc = u.MapVirtualKeyW(vk, 0)
    u.PostMessageW(h, 0x100, vk, 1 | (sc << 16)); time.sleep(0.05)
    if 0x20 <= vk <= 0x5A and vk not in (0x25, 0x26, 0x27, 0x28):
        u.PostMessageW(h, 0x102, ord(name.lower()) if len(name) == 1 else vk, 1 | (sc << 16))
    u.PostMessageW(h, 0x101, vk, 1 | (sc << 16) | (3 << 30))
    print(f'posted key {name} to {h:#x}')


def cmd_drag(x, y, dx, dy):
    h = main_window()
    r = rect(h); o = W.POINT(0, 0); u.ClientToScreen(h, ctypes.byref(o))
    sx, sy = r.left + (r.right - r.left) // 2, r.top + (o.y - r.top) // 2   # middle of the title bar
    u.SetForegroundWindow(h); time.sleep(0.1)
    u.SetCursorPos(sx, sy); time.sleep(0.1); u.mouse_event(2, 0, 0, 0, 0); time.sleep(0.1)
    for i in range(1, 11):
        u.SetCursorPos(sx + dx * i // 10, sy + dy * i // 10); time.sleep(0.03)
    u.mouse_event(4, 0, 0, 0, 0)
    print(f'dragged title bar from {sx},{sy} by {dx},{dy}')


def cmd_dragto(x1, y1, x2, y2, title=None):
    """real-mouse drag inside the game, in client coordinates of the chosen window"""
    h = main_window(title)
    a = W.POINT(x1, y1); b = W.POINT(x2, y2)
    u.ClientToScreen(h, ctypes.byref(a)); u.ClientToScreen(h, ctypes.byref(b))
    u.SetForegroundWindow(h); time.sleep(0.1)
    u.SetCursorPos(a.x, a.y); time.sleep(0.15); u.mouse_event(2, 0, 0, 0, 0); time.sleep(0.15)
    for i in range(1, 16):
        u.SetCursorPos(a.x + (b.x - a.x) * i // 15, a.y + (b.y - a.y) * i // 15); time.sleep(0.03)
    time.sleep(0.1); u.mouse_event(4, 0, 0, 0, 0)
    print(f'dragged from client {x1},{y1} to {x2},{y2} in {text(h)!r}')


def cmd_button(label):
    """press a push button by its text (case and '&' ignored) in any visible game dialog"""
    want = label.replace('&', '').lower(); found = []
    EnumChildProc = ctypes.WINFUNCTYPE(W.BOOL, W.HWND, W.LPARAM)
    def child(c, l):
        if text(c, True).lower() == 'button' and text(c).replace('&', '').lower() == want and u.IsWindowVisible(c):
            found.append(c)
        return True
    cb = EnumChildProc(child)
    for h, pid, n in windows():
        u.EnumChildWindows(h, cb, 0)
    if not found:
        sys.exit(f'no button {label!r}')
    u.PostMessageW(found[0], 0xF5, 0, 0)       # BM_CLICK
    print(f'pressed {label!r} ({found[0]:#x})')


def cmd_launch(exe='MAGIC.EXE', args=''):
    lnk = os.path.join(os.environ.get('TEMP', '.'), 'mtg95_launch.lnk')
    ps = (f"$s=(New-Object -ComObject WScript.Shell).CreateShortcut('{lnk}');"
          f"$s.TargetPath='{os.path.join(GAME, exe)}';$s.Arguments='{args}';$s.WorkingDirectory='{GAME}';$s.Save()")
    subprocess.run(['powershell', '-NoProfile', '-Command', ps], check=True)
    subprocess.Popen(['explorer.exe', lnk])
    print(f'launched {exe} {args}')


def cmd_kill():
    for n in NAMES:
        subprocess.run(['taskkill', '/f', '/im', n], capture_output=True)
    print('killed')


def cmd_log(n=40):
    p = os.path.join(GAME, 'mtg95.log')
    if os.path.exists(p):
        for line in open(p, encoding='latin-1').read().splitlines()[-n:]:
            print(line)


if __name__ == '__main__':
    a = sys.argv[1:]
    c = a[0]
    if c == 'launch': cmd_launch(*a[1:3])
    elif c == 'win': cmd_win()
    elif c == 'shot': cmd_shot(a[1], a[2] if len(a) > 2 else '')
    elif c in ('click', 'rclick', 'dclick'):
        opts = a[3:]
        cmd_click(int(a[1]), int(a[2]), 'real' in opts or 'nofocus' in opts, next((x for x in opts if x not in ('real', 'nofocus')), None),
                  c == 'rclick', 'nofocus' not in opts, c == 'dclick')
    elif c == 'key': cmd_key(a[1], 'real' in a[2:], next((x for x in a[2:] if x != 'real'), None))
    elif c == 'button': cmd_button(' '.join(a[1:]))
    elif c == 'drag': cmd_drag(0, 0, int(a[3]), int(a[4]))
    elif c == 'dragto': cmd_dragto(int(a[1]), int(a[2]), int(a[3]), int(a[4]), a[5] if len(a) > 5 else None)
    elif c == 'kill': cmd_kill()
    elif c == 'log': cmd_log(int(a[1]) if len(a) > 1 else 40)
