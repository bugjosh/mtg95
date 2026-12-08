"""press.py X Y MS: hold the real left mouse button for MS milliseconds at client X,Y of World's window"""
import ctypes, ctypes.wintypes as W, sys, time
u = ctypes.windll.user32
x, y, ms = int(sys.argv[1]), int(sys.argv[2]), int(sys.argv[3])
h = u.FindWindowW('ShandalarMainClass', None)
p = W.POINT(x, y); u.ClientToScreen(h, ctypes.byref(p))
u.SetForegroundWindow(h); time.sleep(0.2)
u.SetCursorPos(p.x, p.y); time.sleep(0.3)
u.mouse_event(2, 0, 0, 0, 0); time.sleep(ms / 1000); u.mouse_event(4, 0, 0, 0, 0)
print(f'held {ms} ms at client {x},{y}')
