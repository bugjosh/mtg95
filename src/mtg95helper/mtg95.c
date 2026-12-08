/* mtg95.dll - runs MicroProse's Magic: The Gathering (ManaLink 1.3) on Windows 10/11. (c) 2026 bugjosh, MIT License.
 *
 * Loaded through an extra import entry added to the game's EXEs (tools: addimport.py). At load it
 * patches the import tables of the game's own modules (every module loaded from the game's folder,
 * now and when more are loaded later) so that:
 *  - the game sees a 1024x768 "virtual screen" (GetSystemMetrics, GetDeviceCaps, desktop rect), or
 *    800x600 (640x480) when a 1024x768 window doesn't fit the screen, e.g. 1920x1080 at 150%;
 *  - the virtual screen's origin is the client area of the game's main window, which gets a title
 *    bar and can be moved; screen-coordinate APIs are translated to and from that origin;
 *  - dialogs that asked to be centred (DS_CENTER) and message boxes are centred on the game;
 *  - display-mode changes are refused (the game runs in a window), and a real one is reported to
 *    the game as its virtual screen (it would size its window to the new resolution);
 *  - GDI batching is off on every thread (the game reads DIB bits right after drawing into them);
 *  - "Not Responding" ghosting is off (the game waits in loops that do not pump messages);
 *  - shell movies, made for the Windows 95 full-screen video mode, play over the game area;
 *  - Read Me opens in Notepad (Write.exe is gone); the Director tutorial started from Help gets
 *    this DLL as well, and in it: its video check no longer needs the 16-bit FileIO XObject (its
 *    script is answered as the player reads it, the disc is not changed), it skips the printer
 *    queries that stall its start, it keeps the desktop's display mode, and maximized fills the
 *    virtual screen with the stage centred;
 *  - the help file opens as HTML pages in the browser (hlp/: WinHelp is gone from Windows 10/11);
 *  - the Windows 95 registry values the game needs to start (ProductId, FirstInstallDateTime) get
 *    stand-ins when Windows has none, so no administrator step is needed; the product flags the
 *    expansion installers wrote (SerialNumber) are given for each expansion disc found in a CD drive,
 *    which brings Spells of the Ancients' Sealed Deck and cards;
 *  - the game, which takes the first CD drive to be "the CD", sees only the drive with a Magic disc
 *    when there is one (an empty DVD drive or a second disc image no longer hides the disc);
 *  - file mappings made with no page protection (accepted by Windows 95) get one; the menu's art
 *    loader's mappings, which it never closed (a handle and about 260 KB a page shown), are closed;
 *  - World's picture, drawn once per screen as in full screen, is kept over a minimise and painted
 *    back (its window never paints: a restore left it black but for the map), and no erase reaches
 *    it once drawn (Windows 10 asks for a second one after a restore by Win+D);
 *  - keys World has no code for (the Windows keys and others past F12, and the browser and media
 *    keys) go to Windows instead: World read them as a 0 key or as letters, and a 0 key made its
 *    screens ignore every click until Esc;
 *  - a window position kept in mtg95.ini that no longer fits the screen is moved back onto it;
 *  - the Tutorial's notes, which wait in a loop of mouse-button checks, no longer keep a CPU core
 *    busy;
 *  - when the game's code page isn't the system's (Windows 11 with "Beta: Use Unicode UTF-8", where
 *    Setup's manifests give the game its locale's code page), its text boxes get their font with
 *    the game's character set, so accented letters show in them;
 *  - World's map runs at its intended speed (its frame limiter never waited), sleeping, not spinning;
 *    World's menus and button screens no longer keep a CPU core busy while they wait for a click;
 *    and a held button acts once, then repeats like a key (a click bought food many times over);
 *    a village whose quest found no destination no longer hangs (a bug in the original game);
 *    its text boxes (the new character's name) and FaceMaker's waiting loops pause too;
 *  - message loops that never wait (a duel's window thread, the Wiz Stats screen's WM_PAINT storm)
 *    wait for the next message instead, so a duel no longer keeps a CPU core busy;
 *  - programs the games start (World, FaceMaker, the menu again) get their path in quotes, so an
 *    install folder whose path has a space in it works (FaceMaker could not find fonts.cv);
 *  - ManaLink's "Local Area Network" asked DirectPlay for IPX, which Windows no longer has; it now
 *    gets TCP/IP ([fixes] lan=0 turns this off). In Manalink.exe this is the only change made;
 *  - optional: [ai] think=N gives the computer N percent of its original thinking time;
 *  - the movies' Indeo 4 video (IV41), which Windows 10/11 cannot decode, gets a decoder for this
 *    process only (iv41/, FFmpeg's decoder, LGPL 2.1+; [video] indeo=0 in the INI turns it off).
 * The origin is kept in mtg95.ini next to the DLL, so the menu, World and FaceMaker share it.
 * What it does is logged to mtg95.log next to the DLL ([debug] log=0 in the INI turns that off;
 * past 1 MB the log becomes mtg95.old.log). [fixes] <name>=0 turns a game-code fix off.
 * Nothing here comes from the game's files.
 */
#define WIN32_LEAN_AND_MEAN
#define _CRT_SECURE_NO_WARNINGS
#define PSAPI_VERSION 2
#include <windows.h>
#include <commdlg.h>
#include <mmsystem.h>
#include <digitalv.h>
#include <psapi.h>
#include <intrin.h>
#include <stdio.h>
#include <stdarg.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <shellapi.h>
#include "iv41/iv41vfw.h"
#include "hlp/hlp.h"

#pragma intrinsic(_ReturnAddress)

#include "version.h"

/* ---------- state ---------- */
static HMODULE g_self;
static char g_dir[MAX_PATH];            /* game folder with trailing backslash */
static size_t g_dirlen;
static char g_exedir[MAX_PATH];   /* folder of the EXE: the Tutorial lives in its own folder */
static size_t g_exedirlen;
static char g_ini[MAX_PATH], g_log[MAX_PATH];
static int g_logging = 1;
static int g_vw = 1024, g_vh = 768;     /* virtual screen size */
static volatile LONG g_ox, g_oy;        /* real (logical) position of virtual (0,0) */
static CRITICAL_SECTION g_cs;
static DWORD g_tls = TLS_OUT_OF_INDEXES;
static INIT_ONCE g_once = INIT_ONCE_STATIC_INIT;

#define MAIN_ADD (WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX)
#define MAIN_DEL (WS_POPUP | WS_THICKFRAME | WS_MAXIMIZEBOX | WS_MAXIMIZE)

#define MAXMAIN 16
typedef struct { HWND h; WNDPROC next; int vx, vy; int keep, cw, ch, drawn; HBITMAP shot; } MainWin;   /* keep, drawn: see keep_picture */
static MainWin g_main[MAXMAIN];

typedef struct { int dialog_pending, dialog_center, msgbox_pending; HHOOK cbt; LONGLONG peek_last; int peek_streak; } TState;
static TState g_dummy;

/* ---------- logging ---------- */
static int g_is_tutorial;          /* this process is the Director tutorial */
static int g_trace_loads;          /* [debug] getproc=1: log LoadLibraryA and GetProcAddress */

static void logf(const char *fmt, ...)
{
    char buf[1200]; int n, k; va_list ap; SYSTEMTIME st; HANDLE f; DWORD w;
    if (!g_logging || !g_log[0]) return;
    GetLocalTime(&st);
    n = _snprintf(buf, 64, "%02d:%02d:%02d.%03d %5lu/%-5lu ", st.wHour, st.wMinute, st.wSecond,
                  st.wMilliseconds, GetCurrentProcessId(), GetCurrentThreadId());
    if (n < 0) n = 0;
    va_start(ap, fmt);
    k = _vsnprintf(buf + n, sizeof buf - 2 - n, fmt, ap);
    va_end(ap);
    n = (k < 0 || k > (int)sizeof buf - 2 - n) ? (int)sizeof buf - 2 : n + k;
    buf[n++] = '\r'; buf[n++] = '\n';
    f = CreateFileA(g_log, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                    NULL, OPEN_ALWAYS, 0, NULL);
    if (f != INVALID_HANDLE_VALUE) { WriteFile(f, buf, n, &w, NULL); CloseHandle(f); }
}

static HMODULE module_of(const void *a)
{
    HMODULE m = NULL;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       (LPCSTR)a, &m);
    return m;
}

static const char *base_name(HMODULE m, char *path)
{
    const char *b;
    if (!m || !GetModuleFileNameA(m, path, MAX_PATH)) return "?";
    b = strrchr(path, '\\');
    return b ? b + 1 : path;
}

static const char *who(const void *a, char *out)   /* out: MAX_PATH + 16 */
{
    char path[MAX_PATH]; HMODULE m = module_of(a);
    if (!m) { sprintf(out, "%p", a); return out; }
    sprintf(out, "%s+%lx", base_name(m, path), (unsigned long)((const BYTE *)a - (const BYTE *)m));
    return out;
}

/* log once per call site (small table) */
#define MAXSITES 256
static const void *g_sites[MAXSITES];
static int first_time(const void *site, int kind)
{
    int i; const void *key = (const BYTE *)site + ((ULONG_PTR)kind << 28);
    EnterCriticalSection(&g_cs);
    for (i = 0; i < MAXSITES && g_sites[i]; i++)
        if (g_sites[i] == key) { LeaveCriticalSection(&g_cs); return 0; }
    if (i < MAXSITES) g_sites[i] = key;
    LeaveCriticalSection(&g_cs);
    return 1;
}

/* ---------- geometry ---------- */
static void origin_to_ini(void)
{
    char b[32];
    sprintf(b, "%ld", g_ox); WritePrivateProfileStringA("window", "x", b, g_ini);
    sprintf(b, "%ld", g_oy); WritePrivateProfileStringA("window", "y", b, g_ini);
}

static void center_origin(void)
{
    RECT wa, fr; int W, H, x, y;
    if (!SystemParametersInfoA(SPI_GETWORKAREA, 0, &wa, 0))
        SetRect(&wa, 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
    SetRect(&fr, 0, 0, g_vw, g_vh);
    AdjustWindowRectEx(&fr, MAIN_ADD, FALSE, 0);
    W = fr.right - fr.left; H = fr.bottom - fr.top;
    x = wa.left + (wa.right - wa.left - W) / 2;
    y = wa.top + (wa.bottom - wa.top - H) / 2;
    if (x < wa.left) x = wa.left;
    if (y < wa.top) y = wa.top;
    g_ox = x - fr.left; g_oy = y - fr.top;
}

/* A window placed from mtg95.ini that would stick out of the screen (it was moved on a larger
   screen, or the game now runs at another size) is moved back inside the work area of the monitor
   it is mostly on. A window whose corners are all on monitors (across two, say) stays put.
   Returns 1 when it moved. */
static int keep_on_screen(void)
{
    RECT fr; POINT c[4]; MONITORINFO mi; HMONITOR m; int k; LONG dx = 0, dy = 0;
    SetRect(&fr, g_ox, g_oy, g_ox + g_vw, g_oy + g_vh);
    AdjustWindowRectEx(&fr, MAIN_ADD, FALSE, 0);
    c[0].x = fr.left;      c[0].y = fr.top;       c[1].x = fr.right - 1; c[1].y = fr.top;
    c[2].x = fr.left;      c[2].y = fr.bottom - 1; c[3].x = fr.right - 1; c[3].y = fr.bottom - 1;
    for (k = 0; k < 4; k++) {
        mi.cbSize = sizeof mi;
        if (!(m = MonitorFromPoint(c[k], MONITOR_DEFAULTTONULL)) || !GetMonitorInfoA(m, &mi) || !PtInRect(&mi.rcWork, c[k])) break;
    }
    if (k == 4) return 0;
    mi.cbSize = sizeof mi;
    if (!GetMonitorInfoA(MonitorFromRect(&fr, MONITOR_DEFAULTTONEAREST), &mi)) return 0;
    if (fr.right > mi.rcWork.right) dx = mi.rcWork.right - fr.right;
    if (fr.bottom > mi.rcWork.bottom) dy = mi.rcWork.bottom - fr.bottom;
    if (fr.left + dx < mi.rcWork.left) dx = mi.rcWork.left - fr.left;      /* the title bar stays on screen */
    if (fr.top + dy < mi.rcWork.top) dy = mi.rcWork.top - fr.top;
    if (!dx && !dy) return 0;
    g_ox += dx; g_oy += dy;
    return 1;
}

/* The game's screen sizes. World and FaceMaker pick their layout by the exact width (640, 800 or
   1024) and assume the matching height, so the virtual screen is always one of these: a 1024x720
   screen gave World a 1024x768 layout in a 720-high window. */
static const int g_sizes[][2] = { { 1024, 768 }, { 800, 600 }, { 640, 480 } };

/* the largest game size with w <= mw and h <= mh, and (when wa is given) whose window, title bar
   included, fits inside wa */
static int pick_size(int mw, int mh, const RECT *wa)
{
    int i; RECT fr;
    for (i = 0; i < 2; i++) {
        if (g_sizes[i][0] > mw || g_sizes[i][1] > mh) continue;
        if (!wa) break;
        SetRect(&fr, 0, 0, g_sizes[i][0], g_sizes[i][1]);
        AdjustWindowRectEx(&fr, MAIN_ADD, FALSE, 0);
        if (fr.right - fr.left <= wa->right - wa->left && fr.bottom - fr.top <= wa->bottom - wa->top) break;
    }
    return i;                            /* 2 (640x480) when nothing larger fits */
}

static BOOL CALLBACK init_geometry(PINIT_ONCE o, PVOID p, PVOID *c)
{
    int sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
    int x, y, iw, ih, i; POINT cap, at; RECT v; MONITORINFO mi; char e[32];
    (void)o; (void)p; (void)c;
    DisableProcessWindowsGhosting();
    x = GetPrivateProfileIntA("window", "x", -100000, g_ini);
    y = GetPrivateProfileIntA("window", "y", -100000, g_ini);
    iw = GetPrivateProfileIntA("screen", "width", 0, g_ini);
    ih = GetPrivateProfileIntA("screen", "height", 0, g_ini);
    /* The menu decides once; World and FaceMaker, which it starts (World starts FaceMaker too), get
       the same size through the environment. Their shared buffers must match, and the window may
       have moved to another monitor since. */
    if (GetEnvironmentVariableA("MTG95_SCREEN", e, sizeof e) && sscanf(e, "%dx%d", &iw, &ih) == 2) {
        i = pick_size(iw, ih, NULL);
    } else if (iw > 0 && ih > 0) {       /* chosen in the INI: kept even if the window won't fit */
        i = pick_size(iw < sw ? iw : sw, ih < sh ? ih : sh, NULL);
    } else {                             /* the largest that fits the monitor the game opens on */
        at.x = x == -100000 ? 0 : x; at.y = y == -100000 ? 0 : y;
        mi.cbSize = sizeof mi;
        if (!GetMonitorInfoA(MonitorFromPoint(at, MONITOR_DEFAULTTOPRIMARY), &mi) &&
            !SystemParametersInfoA(SPI_GETWORKAREA, 0, &mi.rcWork, 0))
            SetRect(&mi.rcWork, 0, 0, sw, sh);
        i = pick_size(sw, sh, &mi.rcWork);
        if (i) logf("a 1024x768 window doesn't fit this screen's work area (%ldx%ld): the game runs at %dx%d",
                    mi.rcWork.right - mi.rcWork.left, mi.rcWork.bottom - mi.rcWork.top, g_sizes[i][0], g_sizes[i][1]);
    }
    g_vw = g_sizes[i][0]; g_vh = g_sizes[i][1];
    sprintf(e, "%dx%d", g_vw, g_vh);
    SetEnvironmentVariableA("MTG95_SCREEN", e);
    SetRect(&v, x, y, x + g_vw, y + g_vh);
    cap.x = x + g_vw / 2; cap.y = y - 8;                 /* the title bar must be on a monitor */
    if (x != -100000 && MonitorFromRect(&v, MONITOR_DEFAULTTONULL) &&
        MonitorFromPoint(cap, MONITOR_DEFAULTTONULL)) {
        g_ox = x; g_oy = y;
        if (keep_on_screen())
            logf("virtual screen %dx%d, origin %d,%d from mtg95.ini moved to %ld,%ld: the window didn't fit there (real screen %dx%d)",
                 g_vw, g_vh, x, y, g_ox, g_oy, sw, sh);
        else
            logf("virtual screen %dx%d, origin %d,%d from mtg95.ini (real screen %dx%d)", g_vw, g_vh, x, y, sw, sh);
    } else {
        center_origin();
        logf("virtual screen %dx%d, origin %ld,%ld centred (real screen %dx%d)", g_vw, g_vh, g_ox, g_oy, sw, sh);
    }
    return TRUE;
}

static void geom(void) { InitOnceExecuteOnce(&g_once, init_geometry, NULL, NULL); }

static void to_real(POINT *p) { p->x += g_ox; p->y += g_oy; }
static void to_virt(POINT *p) { p->x -= g_ox; p->y -= g_oy; }
static int is_desktop(HWND h) { return h == NULL || h == GetDesktopWindow(); }
static int is_toplevel(HWND h) { return h && !(GetWindowLongA(h, GWL_STYLE) & WS_CHILD); }

static int main_index(HWND h)
{
    int i;
    if (!h) return -1;
    for (i = 0; i < MAXMAIN; i++) if (g_main[i].h == h) return i;
    return -1;
}

/* real window rect for a main window whose client area should be at virtual (vx,vy) size w x h */
static RECT main_frame(HWND h, int vx, int vy, int w, int ht)
{
    RECT rc;
    SetRect(&rc, vx + g_ox, vy + g_oy, vx + g_ox + w, vy + g_oy + ht);
    AdjustWindowRectEx(&rc, (DWORD)GetWindowLongA(h, GWL_STYLE), GetMenu(h) != NULL,
                       (DWORD)GetWindowLongA(h, GWL_EXSTYLE));
    return rc;
}

static void center_real(HWND h, const char *what)
{
    RECT r; int w, ht, x, y;
    GetWindowRect(h, &r);
    w = r.right - r.left; ht = r.bottom - r.top;
    x = g_ox + (g_vw - w) / 2; y = g_oy + (g_vh - ht) / 2;
    SetWindowPos(h, NULL, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    logf("centred %s %dx%d: %ld,%ld -> %d,%d", what, w, ht, r.left, r.top, x, y);
}

/* ---------- per-thread state and CBT hook (dialog placement) ---------- */
static int is_dialog_class(LPCSTR c)
{
    if (IS_INTRESOURCE(c)) return (ULONG_PTR)c == 0x8002;
    return c && !strcmp(c, "#32770");
}

/* Text boxes when the game's code page isn't the system's. With "Beta: Use Unicode UTF-8" on, Windows 11 gives the
   game's programs their locale's code page through the manifest Setup puts next to them (1252 for English), but GDI
   keeps the system's, 65001: a font made with the default character set (a dialog's font from its template, such as
   the Deck Info box's "Benguiat Bk BT") is a UTF-8 font. A text box takes its code page from its font's character set,
   so the 1252 letters the game keeps and the player types (Windows passes typed letters to the game's windows in the
   keyboard's code page) showed as diamonds. Each text box of the game gets, instead of such a font, the same font with
   the character set of the game's code page. Fonts are kept for reuse, so their number stays small. */
static int g_cp_fix;           /* the game's code page differs from the system's */
static BYTE g_cp_charset;      /* the character set of the game's code page */

static void cp_fix_init(void)
{
    HKEY k; char v[16] = ""; DWORD n = sizeof v - 1, type; CHARSETINFO ci;
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "SYSTEM\\CurrentControlSet\\Control\\Nls\\CodePage", 0, KEY_READ, &k)) return;
    if (RegQueryValueExA(k, "ACP", NULL, &type, (BYTE *)v, &n) || type != REG_SZ) v[0] = 0;
    RegCloseKey(k);
    if (!v[0] || (UINT)atoi(v) == GetACP()) return;
    if (!TranslateCharsetInfo((DWORD *)(ULONG_PTR)GetACP(), &ci, TCI_SRCCODEPAGE)) return;
    g_cp_charset = (BYTE)ci.ciCharset;
    g_cp_fix = 1;
    logf("code page: the system's is %s, the game's %u; text boxes get their font with character set %u", v, GetACP(), (unsigned)g_cp_charset);
}

static HFONT cp_font(HFONT f)
{
    static struct { LOGFONTA lf; HFONT f; } cache[8];
    static int used;
    LOGFONTA lf; int k;
    memset(&lf, 0, sizeof lf);
    if (!f || GetObjectA(f, sizeof lf, &lf) != sizeof lf || lf.lfCharSet == g_cp_charset) return f;
    if (lf.lfCharSet != DEFAULT_CHARSET && lf.lfCharSet != 254) return f;     /* 254: the default character set on a UTF-8 system */
    lf.lfCharSet = g_cp_charset;
    for (k = 0; k < used; k++)      /* the name's buffer past its end isn't the font's: compare the name as a string */
        if (!memcmp(&cache[k].lf, &lf, offsetof(LOGFONTA, lfFaceName)) && !strcmp(cache[k].lf.lfFaceName, lf.lfFaceName)) return cache[k].f;
    if (used == 8) return f;
    if (!(cache[used].f = CreateFontIndirectA(&lf))) return f;
    cache[used].lf = lf;
    logf("text box font '%s' %ld: a copy with character set %u", lf.lfFaceName, lf.lfHeight, (unsigned)g_cp_charset);
    return cache[used++].f;
}

static LRESULT CALLBACK cp_edit_proc(HWND h, UINT msg, WPARAM w, LPARAM l)
{
    WNDPROC prev = (WNDPROC)GetPropA(h, "mtg95.edit");
    if (!prev) return DefWindowProcA(h, msg, w, l);
    if (msg == WM_SETFONT) w = (WPARAM)cp_font((HFONT)w);
    else if (msg == WM_NCDESTROY) { SetWindowLongPtrA(h, GWLP_WNDPROC, (LONG_PTR)prev); RemovePropA(h, "mtg95.edit"); }
    return CallWindowProcA(prev, h, msg, w, l);
}

static LRESULT CALLBACK cbt_proc(int code, WPARAM w, LPARAM l)
{
    TState *t = (TState *)TlsGetValue(g_tls);
    char cls[16];
    if (g_cp_fix && code == HCBT_CREATEWND && GetClassNameA((HWND)w, cls, sizeof cls) && !_stricmp(cls, "Edit") && !IsWindowUnicode((HWND)w)) {
        LONG_PTR prev = GetWindowLongPtrA((HWND)w, GWLP_WNDPROC);
        if (prev && SetPropA((HWND)w, "mtg95.edit", (HANDLE)prev)) SetWindowLongPtrA((HWND)w, GWLP_WNDPROC, (LONG_PTR)cp_edit_proc);
    }
    if (t && code == HCBT_CREATEWND) {
        CREATESTRUCTA *cs = ((CBT_CREATEWNDA *)l)->lpcs;
        if (t->dialog_pending && !(cs->style & WS_CHILD) && is_dialog_class(cs->lpszClass)) {
            t->dialog_pending = 0;
            if (t->dialog_center) {
                int nx = g_ox + (g_vw - cs->cx) / 2, ny = g_oy + (g_vh - cs->cy) / 2;
                logf("dialog %dx%d (DS_CENTER) placed at %d,%d instead of %d,%d", cs->cx, cs->cy, nx, ny, cs->x, cs->y);
                cs->x = nx; cs->y = ny;
            }
        }
    } else if (t && code == HCBT_ACTIVATE && t->msgbox_pending) {
        char c[16];
        if (GetClassNameA((HWND)w, c, sizeof c) && !strcmp(c, "#32770")) {
            t->msgbox_pending = 0;
            center_real((HWND)w, "message box");
        }
    }
    return CallNextHookEx(NULL, code, w, l);
}

static TState *thread_state(void)
{
    TState *t = (TState *)TlsGetValue(g_tls);
    if (!t) {
        t = (TState *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof *t);
        if (!t) return &g_dummy;
        TlsSetValue(g_tls, t);
        t->cbt = SetWindowsHookExA(WH_CBT, cbt_proc, NULL, GetCurrentThreadId());
        GdiSetBatchLimit(1);
    }
    return t;
}

/* ---------- main windows ---------- */
static BOOL CALLBACK move_other(HWND h, LPARAM lp)
{
    const LONG *m = (const LONG *)lp; DWORD pid; RECT r; UINT f;
    if ((HWND)(LONG_PTR)m[0] == h) return TRUE;
    if (GetWindowThreadProcessId(h, &pid) && pid == GetCurrentProcessId() && !IsIconic(h) && GetWindowRect(h, &r)) {
        f = SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER;
        if (GetWindowThreadProcessId(h, NULL) != GetCurrentThreadId()) f |= SWP_ASYNCWINDOWPOS;
        SetWindowPos(h, NULL, r.left + m[1], r.top + m[2], 0, 0, f);
    }
    return TRUE;
}

static void main_moved(HWND h, int i)
{
    POINT c = { 0, 0 }; LONG nox, noy, m[3];
    if (IsIconic(h) || !ClientToScreen(h, &c)) return;
    nox = c.x - g_main[i].vx; noy = c.y - g_main[i].vy;
    if (nox == g_ox && noy == g_oy) return;
    m[0] = (LONG)(LONG_PTR)h; m[1] = nox - g_ox; m[2] = noy - g_oy;
    g_ox = nox; g_oy = noy;
    EnumWindows(move_other, (LPARAM)m);
}

/* World's main window (ShandalarMainClass) never paints: its window procedure (0x4ce61a) passes
   WM_PAINT to DefWindowProc, and its class brush is black. World draws each screen once, straight
   to the window, as it could full-screen in 1997. Minimising the window throws that picture away, so
   after a restore the screen was black except what World redraws on its own (the map's view): no
   frame, buttons, gold or food. Its picture is copied as it is minimised and painted back when it
   is restored.
   Once the window has been painted, no erase reaches it either: an erase can only paint World's
   picture black, and World never asks for one. Windows 10 needs this: restoring by Win+D asks for a
   second repaint after the first, with the picture still on the window, and that erase blanked it. */
static void keep_picture(int i, const char *why)
{
    static int told;
    HWND h = g_main[i].h; HDC dc, mdc; HBITMAP b; HGDIOBJ o; int ok = 0;
    if (!g_main[i].keep || g_main[i].shot || g_main[i].cw <= 0 || g_main[i].ch <= 0 || !(dc = GetDC(h))) return;
    mdc = CreateCompatibleDC(dc);
    b = mdc ? CreateCompatibleBitmap(dc, g_main[i].cw, g_main[i].ch) : NULL;
    if (b) {
        o = SelectObject(mdc, b);
        ok = BitBlt(mdc, 0, 0, g_main[i].cw, g_main[i].ch, dc, 0, 0, SRCCOPY);
        SelectObject(mdc, o);
    }
    if (ok) g_main[i].shot = b; else if (b) DeleteObject(b);
    if (mdc) DeleteDC(mdc);
    ReleaseDC(h, dc);
    if (told < 3) { told++; logf("World's window is being minimised (%s): its picture (%dx%d) is %s", why, g_main[i].cw, g_main[i].ch, ok ? "kept for the restore" : "LOST, copy failed"); }
}

static int paint_kept(HWND h, int i)
{
    static int told;
    PAINTSTRUCT ps; HDC mdc; HGDIOBJ o;
    if (!g_main[i].shot || IsIconic(h)) return 0;
    BeginPaint(h, &ps);
    if ((mdc = CreateCompatibleDC(ps.hdc)) != NULL) {
        o = SelectObject(mdc, g_main[i].shot);
        BitBlt(ps.hdc, 0, 0, g_main[i].cw, g_main[i].ch, mdc, 0, 0, SRCCOPY);
        SelectObject(mdc, o);
        DeleteDC(mdc);
    }
    EndPaint(h, &ps);
    DeleteObject(g_main[i].shot);
    g_main[i].shot = NULL;
    if (told < 3) { told++; logf("World's window is restored: its picture is painted back"); }
    return 1;
}

static LRESULT CALLBACK main_proc(HWND h, UINT msg, WPARAM w, LPARAM l)
{
    int i = main_index(h); WNDPROC next; LRESULT r; RECT rc;
    if (i < 0) return DefWindowProcA(h, msg, w, l);
    next = g_main[i].next;
    switch (msg) {
    case WM_WINDOWPOSCHANGING:  /* a minimise from anywhere (taskbar, Win+D, ShowWindow) comes this way first: */
        if (IsIconic(h) && GetWindowRect(h, &rc) && rc.left > -32000)  /* minimised, not yet moved away */
            keep_picture(i, "window position");
        break;
    case WM_WINDOWPOSCHANGED:
        if (!IsIconic(h) && GetClientRect(h, &rc)) { g_main[i].cw = rc.right; g_main[i].ch = rc.bottom; }
        if (!(((const WINDOWPOS *)l)->flags & SWP_NOMOVE)) main_moved(h, i);
        break;
    case WM_ERASEBKGND:         /* the kept picture is about to be painted back, or World's picture is there: no black */
        if ((g_main[i].shot || g_main[i].drawn) && !IsIconic(h)) {
            static int told;
            if (!g_main[i].shot && told < 3) { told++; logf("World's window: an erase was asked for and skipped (its picture is still on the window)"); }
            return 1;
        }
        break;
    case WM_PAINT:
        if (paint_kept(h, i)) return 0;
        r = CallWindowProcA(next, h, msg, w, l);
        if (g_main[i].keep) g_main[i].drawn = 1;    /* the first paint, when the window appears, erases as before */
        return r;
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        /* World turns a key into its own code by the scan code, through a table (0x581270, read at
           0x41d0e0) that ends at F12 (0x58). Past it are empty entries (0x59-0x5c, the Windows keys
           among them) and then other data (0x5d on: the menu key, media and browser keys). An empty
           entry puts a 0 in World's key queue, and with it there its screens ignored every click
           until Esc was pressed: pressing the Windows key to open Start, or Win+D, did that. Such a
           key goes to Windows' default handling instead. So do the browser and media keys (volume,
           play, ...), which came after World: their scan codes are the letters' with the extended
           bit, which World doesn't look at (volume up would be B). */
        if (g_main[i].keep && (((l >> 16) & 0xFF) > 0x58 || (w >= VK_BROWSER_BACK && w <= VK_LAUNCH_APP2))) {
            static int told;
            if (told < 3) { told++; logf("World's window: key %02x (scan code %02x) isn't one World knows; not passed to it", (unsigned)w & 0xFF, (unsigned)(l >> 16) & 0xFF); }
            return DefWindowProcA(h, msg, w, l);
        }
        break;
    case WM_EXITSIZEMOVE:
        origin_to_ini();
        logf("main window moved by the user: origin now %ld,%ld", g_ox, g_oy);
        break;
    case WM_SYSCOMMAND:
        if ((w & 0xFFF0) == SC_MAXIMIZE) return 0;
        if ((w & 0xFFF0) == SC_MINIMIZE && !IsIconic(h)) keep_picture(i, "minimise command");
        break;
    case WM_DISPLAYCHANGE:      /* the game sizes its window to the new resolution: its screen stays the virtual one */
        if (LOWORD(l) != g_vw || HIWORD(l) != g_vh)
            logf("display changed to %ux%u: the game is told %dx%d, its virtual screen", LOWORD(l), HIWORD(l), g_vw, g_vh);
        l = MAKELPARAM(g_vw, g_vh);
        break;
    case WM_GETMINMAXINFO: {    /* the Director tutorial caps its window at the screen size: room for the title bar */
        MINMAXINFO *mm = (MINMAXINFO *)l;
        r = CallWindowProcA(next, h, msg, w, l);
        SetRect(&rc, 0, 0, g_vw, g_vh);
        AdjustWindowRectEx(&rc, (DWORD)GetWindowLongA(h, GWL_STYLE), GetMenu(h) != NULL, (DWORD)GetWindowLongA(h, GWL_EXSTYLE));
        if (mm->ptMaxTrackSize.x < rc.right - rc.left) mm->ptMaxTrackSize.x = rc.right - rc.left;
        if (mm->ptMaxTrackSize.y < rc.bottom - rc.top) mm->ptMaxTrackSize.y = rc.bottom - rc.top;
        if (mm->ptMaxSize.x < rc.right - rc.left) mm->ptMaxSize.x = rc.right - rc.left;
        if (mm->ptMaxSize.y < rc.bottom - rc.top) mm->ptMaxSize.y = rc.bottom - rc.top;
        return r;
    }
    case WM_NCDESTROY:
        r = CallWindowProcA(next, h, msg, w, l);
        g_main[i].h = NULL;
        if (g_main[i].shot) { DeleteObject(g_main[i].shot); g_main[i].shot = NULL; }
        origin_to_ini();
        return r;
    }
    return CallWindowProcA(next, h, msg, w, l);
}

static void add_main(HWND h, int vx, int vy)
{
    int i; char c[32]; RECT rc;
    EnterCriticalSection(&g_cs);
    for (i = 0; i < MAXMAIN && g_main[i].h; i++) ;
    if (i < MAXMAIN) {
        g_main[i].vx = vx; g_main[i].vy = vy;
        g_main[i].keep = GetClassNameA(h, c, sizeof c) && !strcmp(c, "ShandalarMainClass");
        g_main[i].shot = NULL; g_main[i].drawn = 0;
        g_main[i].cw = g_main[i].ch = 0;
        if (GetClientRect(h, &rc)) { g_main[i].cw = rc.right; g_main[i].ch = rc.bottom; }
        g_main[i].next = (WNDPROC)GetWindowLongA(h, GWLP_WNDPROC);
        g_main[i].h = h;
        SetWindowLongA(h, GWLP_WNDPROC, (LONG)(LONG_PTR)main_proc);
    }
    LeaveCriticalSection(&g_cs);
}

static int is_main_candidate(LPCSTR cls, DWORD style, int w, int ht, const void *ra)
{
    char path[MAX_PATH]; const char *b;
    if (style & WS_CHILD) return 0;
    if (!IS_INTRESOURCE(cls) && cls && (!_stricmp(cls, "RJC_MovieClass") ||    /* movie backdrop: covers the game */
                                        !_stricmp(cls, "DIR_COVER")))          /* Director's cover around the stage */
        return 0;
    if ((style & WS_CAPTION) == WS_CAPTION) return 0;
    if (w == CW_USEDEFAULT || w < 640 || ht < 480) return 0;
    b = base_name(module_of(ra), path);
    if (!_stricmp(b, "MAGVID.DLL") || !_stricmp(b, "STATWIN.DLL")) return 0;
    return 1;
}

/* ---------- hooks: screen size ---------- */
static int WINAPI h_GetSystemMetrics(int n)
{
    geom();
    switch (n) {
    case SM_CXSCREEN: case SM_CXFULLSCREEN: case SM_CXVIRTUALSCREEN: return g_vw;
    case SM_CYSCREEN: case SM_CYFULLSCREEN: case SM_CYVIRTUALSCREEN: return g_vh;
    case SM_XVIRTUALSCREEN: case SM_YVIRTUALSCREEN: return 0;
    case SM_CMONITORS: return 1;
    }
    return GetSystemMetrics(n);
}

static int WINAPI h_GetDeviceCaps(HDC dc, int i)
{
    int r = GetDeviceCaps(dc, i);
    if ((i == HORZRES || i == VERTRES || i == DESKTOPHORZRES || i == DESKTOPVERTRES) &&
        GetDeviceCaps(dc, TECHNOLOGY) == DT_RASDISPLAY) {
        int cap;
        geom();
        cap = (i == HORZRES || i == DESKTOPHORZRES) ? g_vw : g_vh;
        if (r > cap) r = cap;
    }
    return r;
}

static LONG WINAPI h_ChangeDisplaySettingsA(DEVMODEA *dm, DWORD flags)
{
    char w[MAX_PATH + 16];
    if (dm) logf("ChangeDisplaySettingsA(%lux%lu, %lu bpp, flags %lx) from %s refused (game runs in a window)",
                 dm->dmPelsWidth, dm->dmPelsHeight, dm->dmBitsPerPel, flags, who(_ReturnAddress(), w));
    else logf("ChangeDisplaySettingsA(NULL) from %s ignored", who(_ReturnAddress(), w));
    return DISP_CHANGE_SUCCESSFUL;
}

/* ---------- hooks: coordinates ---------- */
static BOOL WINAPI h_GetCursorPos(LPPOINT p)
{
    BOOL r = GetCursorPos(p);
    geom();
    if (r) to_virt(p);
    return r;
}

static BOOL WINAPI h_SetCursorPos(int x, int y) { geom(); return SetCursorPos(x + g_ox, y + g_oy); }

static HWND WINAPI h_WindowFromPoint(POINT p) { geom(); to_real(&p); return WindowFromPoint(p); }

static BOOL WINAPI h_ClientToScreen(HWND h, LPPOINT p)
{
    BOOL r = ClientToScreen(h, p);
    geom();
    if (r) to_virt(p);
    return r;
}

static BOOL WINAPI h_ScreenToClient(HWND h, LPPOINT p)
{
    POINT q = *p; BOOL r;
    geom(); to_real(&q);
    r = ScreenToClient(h, &q);
    if (r) *p = q;
    return r;
}

static BOOL WINAPI h_GetWindowRect(HWND h, LPRECT rc)
{
    BOOL r; POINT o = { 0, 0 };
    geom();
    if (h && h == GetDesktopWindow()) { SetRect(rc, 0, 0, g_vw, g_vh); return TRUE; }
    if (main_index(h) >= 0) {
        r = GetClientRect(h, rc) && ClientToScreen(h, &o);
        if (r) OffsetRect(rc, o.x, o.y);
    } else r = GetWindowRect(h, rc);
    if (r) OffsetRect(rc, -g_ox, -g_oy);
    return r;
}

static BOOL WINAPI h_GetClientRect(HWND h, LPRECT rc)
{
    if (h && h == GetDesktopWindow()) { geom(); SetRect(rc, 0, 0, g_vw, g_vh); return TRUE; }
    return GetClientRect(h, rc);
}

static int WINAPI h_MapWindowPoints(HWND from, HWND to, LPPOINT pts, UINT n)
{
    int fs, ts, r; UINT i; short dx, dy;
    geom();
    fs = is_desktop(from); ts = is_desktop(to);
    if (fs && !ts) for (i = 0; i < n; i++) to_real(&pts[i]);
    r = MapWindowPoints(from, to, pts, n);
    if (ts && !fs) for (i = 0; i < n; i++) to_virt(&pts[i]);
    if (r && fs != ts) {
        dx = (short)LOWORD(r); dy = (short)HIWORD(r);
        if (fs) { dx = (short)(dx + g_ox); dy = (short)(dy + g_oy); }
        else { dx = (short)(dx - g_ox); dy = (short)(dy - g_oy); }
        r = (int)MAKELONG(dx, dy);
    }
    return r;
}

static BOOL WINAPI h_TrackPopupMenu(HMENU m, UINT f, int x, int y, int res, HWND h, const RECT *rc)
{
    geom();
    return TrackPopupMenu(m, f, x + g_ox, y + g_oy, res, h, rc);
}

static BOOL WINAPI h_MoveWindow(HWND h, int x, int y, int w, int ht, BOOL repaint)
{
    int i; char wb[MAX_PATH + 16];
    geom();
    if (g_trace_loads) logf("MoveWindow(%p%s, %d,%d %dx%d) from %s", (void *)h, main_index(h) >= 0 ? " main" : "", x, y, w, ht, who(_ReturnAddress(), wb));
    if (is_toplevel(h)) {
        if ((i = main_index(h)) >= 0) {
            RECT rc = main_frame(h, x, y, w, ht);
            g_main[i].vx = x; g_main[i].vy = y;
            return MoveWindow(h, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, repaint);
        }
        x += g_ox; y += g_oy;
    }
    return MoveWindow(h, x, y, w, ht, repaint);
}

static BOOL WINAPI h_SetWindowPos(HWND h, HWND after, int x, int y, int cx, int cy, UINT f)
{
    int i; char w[MAX_PATH + 16];
    geom();
    if (g_trace_loads) logf("SetWindowPos(%p%s, %p, %d,%d %dx%d, %04x) from %s", (void *)h, main_index(h) >= 0 ? " main" : "", (void *)after, x, y, cx, cy, f, who(_ReturnAddress(), w));
    if (is_toplevel(h)) {
        if ((i = main_index(h)) >= 0) {
            if (after == HWND_TOPMOST && !(f & SWP_NOZORDER)) {
                if (first_time(_ReturnAddress(), 1))
                    logf("SetWindowPos(main, HWND_TOPMOST) from %s -> HWND_TOP", who(_ReturnAddress(), w));
                after = HWND_TOP;
            }
            if (!(f & SWP_NOMOVE) || !(f & SWP_NOSIZE)) {
                RECT cur, rc;
                h_GetWindowRect(h, &cur);
                if (f & SWP_NOMOVE) { x = cur.left; y = cur.top; }
                if (f & SWP_NOSIZE) { cx = cur.right - cur.left; cy = cur.bottom - cur.top; }
                g_main[i].vx = x; g_main[i].vy = y;
                rc = main_frame(h, x, y, cx, cy);
                x = rc.left; y = rc.top; cx = rc.right - rc.left; cy = rc.bottom - rc.top;
                f &= ~(SWP_NOMOVE | SWP_NOSIZE);
            }
            return SetWindowPos(h, after, x, y, cx, cy, f);
        }
        if (!(f & SWP_NOMOVE)) { x += g_ox; y += g_oy; }
    }
    return SetWindowPos(h, after, x, y, cx, cy, f);
}

static HWND WINAPI h_CreateWindowExA(DWORD ex, LPCSTR cls, LPCSTR name, DWORD style, int x, int y, int w,
                                     int ht, HWND parent, HMENU menu, HINSTANCE inst, LPVOID param)
{
    const void *ra = _ReturnAddress();
    int ismain = 0, vx = x, vy = y, w0 = w, h0 = ht; DWORD ostyle = style, oex = ex; HWND r;
    char wb[MAX_PATH + 16], cb[16];
    geom(); thread_state();
    if (!(style & WS_CHILD)) {
        if (is_main_candidate(cls, style, w, ht, ra)) {
            RECT rc;
            ismain = 1;
            if (x == CW_USEDEFAULT) vx = vy = 0;
            style = (style & ~MAIN_DEL) | MAIN_ADD;
            ex &= ~WS_EX_TOPMOST;
            SetRect(&rc, vx + g_ox, vy + g_oy, vx + g_ox + w, vy + g_oy + ht);
            AdjustWindowRectEx(&rc, style, menu != NULL, ex);
            x = rc.left; y = rc.top; w = rc.right - rc.left; ht = rc.bottom - rc.top;
        } else if (x != CW_USEDEFAULT) { x += g_ox; y += g_oy; }
    }
    r = CreateWindowExA(ex, cls, name, style, x, y, w, ht, parent, menu, inst, param);
    /* the main window every time; other top-level windows (a duel's shuffle animation makes dozens)
       the first time each call site makes one */
    if (g_trace_loads || (!(ostyle & WS_CHILD) && (ismain || first_time(ra, 13)))) {
        if (IS_INTRESOURCE(cls)) sprintf(cb, "#%u", (unsigned)(ULONG_PTR)cls);
        logf("CreateWindowExA %s from %s class '%s' title '%s' style %08lx ex %08lx at %d,%d %dx%d -> %p%s",
             ostyle & WS_CHILD ? "child" : "top-level", who(ra, wb), IS_INTRESOURCE(cls) ? cb : cls, name ? name : "", ostyle, oex, vx, vy, w0, h0, r,
             ismain ? " = MAIN WINDOW (title bar added)" : "");
    }
    if (r && ismain) add_main(r, vx, vy);
    return r;
}

static LONG WINAPI h_SetWindowLongA(HWND h, int idx, LONG v)
{
    int i = main_index(h); char w[MAX_PATH + 16];
    if (i >= 0) {
        if (idx == GWL_STYLE) {
            LONG nv = (v & ~(LONG)MAIN_DEL) | MAIN_ADD;
            if (first_time(_ReturnAddress(), 2))
                logf("SetWindowLongA(main, GWL_STYLE, %08lx) from %s -> %08lx", v, who(_ReturnAddress(), w), nv);
            v = nv;
        } else if (idx == GWL_EXSTYLE) {
            v &= ~WS_EX_TOPMOST;
        } else if (idx == GWLP_WNDPROC) {     /* the game subclasses its main window: keep ours on top */
            WNDPROC prev = g_main[i].next;
            g_main[i].next = (WNDPROC)(LONG_PTR)v;
            return (LONG)(LONG_PTR)prev;
        }
    }
    return SetWindowLongA(h, idx, v);
}

static BOOL WINAPI h_ShowWindow(HWND h, int cmd)
{
    char w[MAX_PATH + 16]; int i;
    if (cmd == SW_SHOWMAXIMIZED && (i = main_index(h)) >= 0) {
        /* maximized = the whole virtual screen: a window that fills it, at its origin. The Director
           tutorial first sizes its window to the stage plus a title bar (the size to restore to), then
           maximizes it and centres the stage in the screen. */
        RECT rc;
        geom();
        rc = main_frame(h, 0, 0, g_vw, g_vh);
        g_main[i].vx = g_main[i].vy = 0;
        SetWindowPos(h, NULL, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, SWP_NOZORDER | SWP_NOACTIVATE);
        if (first_time(_ReturnAddress(), 3)) logf("ShowWindow(main, SW_SHOWMAXIMIZED) from %s -> SW_SHOW filling the virtual screen", who(_ReturnAddress(), w));
        cmd = SW_SHOW;
    }
    return ShowWindow(h, cmd);
}

static HDC WINAPI h_GetDC(HWND h)
{
    char w[MAX_PATH + 16];
    thread_state();
    if (is_desktop(h) && first_time(_ReturnAddress(), 4)) logf("GetDC(screen) from %s", who(_ReturnAddress(), w));
    return GetDC(h);
}

static HDC WINAPI h_GetWindowDC(HWND h)
{
    char w[MAX_PATH + 16];
    thread_state();
    if (main_index(h) >= 0) {           /* no title bar in 1997: the window DC was the client DC */
        if (first_time(_ReturnAddress(), 5)) logf("GetWindowDC(main) from %s -> client DC", who(_ReturnAddress(), w));
        return GetDC(h);
    }
    if (is_desktop(h) && first_time(_ReturnAddress(), 6)) logf("GetWindowDC(screen) from %s", who(_ReturnAddress(), w));
    return GetWindowDC(h);
}

/* ---------- hooks: dialogs and message boxes ---------- */
static DWORD template_style(const void *t)
{
    const WORD *w = (const WORD *)t;
    if (!t) return 0;
    return (w[0] == 1 && w[1] == 0xFFFF) ? ((const DWORD *)t)[3] : ((const DWORD *)t)[0];
}

static DWORD resource_style(HINSTANCE inst, LPCSTR name)
{
    HRSRC r = FindResourceA(inst, name, (LPCSTR)RT_DIALOG); HGLOBAL g;
    if (!r || !(g = LoadResource(inst, r))) return 0;
    return template_style(LockResource(g));
}

static void dialog_note(TState *t, DWORD style, const char *api, LPCSTR name, const void *ra)
{
    char w[MAX_PATH + 16];
    t->dialog_pending = 1;
    t->dialog_center = (style & DS_CENTER) != 0;
    logf("%s(%s%lu) from %s, style %08lx", api, IS_INTRESOURCE(name) ? "id " : "",
         IS_INTRESOURCE(name) ? (unsigned long)(ULONG_PTR)name : 0UL, who(ra, w), style);
}

static INT_PTR WINAPI h_DialogBoxParamA(HINSTANCE inst, LPCSTR name, HWND owner, DLGPROC proc, LPARAM p)
{
    TState *t; INT_PTR r;
    geom(); t = thread_state();
    dialog_note(t, resource_style(inst, name), "DialogBoxParamA", name, _ReturnAddress());
    r = DialogBoxParamA(inst, name, owner, proc, p);
    t->dialog_pending = 0;
    return r;
}

static HWND WINAPI h_CreateDialogParamA(HINSTANCE inst, LPCSTR name, HWND owner, DLGPROC proc, LPARAM p)
{
    TState *t; HWND r;
    geom(); t = thread_state();
    dialog_note(t, resource_style(inst, name), "CreateDialogParamA", name, _ReturnAddress());
    r = CreateDialogParamA(inst, name, owner, proc, p);
    t->dialog_pending = 0;
    return r;
}

static INT_PTR WINAPI h_DialogBoxIndirectParamA(HINSTANCE inst, LPCDLGTEMPLATEA tp, HWND owner, DLGPROC proc, LPARAM p)
{
    TState *t; INT_PTR r;
    geom(); t = thread_state();
    dialog_note(t, template_style(tp), "DialogBoxIndirectParamA", NULL, _ReturnAddress());
    r = DialogBoxIndirectParamA(inst, tp, owner, proc, p);
    t->dialog_pending = 0;
    return r;
}

static HWND WINAPI h_CreateDialogIndirectParamA(HINSTANCE inst, LPCDLGTEMPLATEA tp, HWND owner, DLGPROC proc, LPARAM p)
{
    TState *t; HWND r;
    geom(); t = thread_state();
    dialog_note(t, template_style(tp), "CreateDialogIndirectParamA", NULL, _ReturnAddress());
    r = CreateDialogIndirectParamA(inst, tp, owner, proc, p);
    t->dialog_pending = 0;
    return r;
}

static int WINAPI h_MessageBoxA(HWND owner, LPCSTR text, LPCSTR cap, UINT type)
{
    TState *t; int r; char w[MAX_PATH + 16];
    geom(); t = thread_state();
    logf("MessageBoxA from %s: [%s] %.300s", who(_ReturnAddress(), w), cap ? cap : "", text ? text : "");
    t->msgbox_pending = 1;
    r = MessageBoxA(owner, text, cap, type);
    t->msgbox_pending = 0;
    logf("MessageBoxA returned %d", r);
    return r;
}

/* ---------- hooks: movies ---------- */
/* The shell plays movies with MCI_MCIAVI_PLAY_FULLSCREEN, the Windows 95 AVI player's own
   full-screen video mode, into a 0x0 popup. Windows 10/11 has no such mode: the movie plays with
   nothing on screen. Instead the popup is made to fill the game area, the picture is stretched
   to it (keeping its shape) and the movie plays in that window. */
#ifndef MCI_MCIAVI_PLAY_FULLSCREEN
#define MCI_MCIAVI_PLAY_FULLSCREEN 0x02000000L
#endif
typedef MCIERROR (WINAPI *mciSendCommandA_t)(MCIDEVICEID, UINT, DWORD_PTR, DWORD_PTR);
static MCIDEVICEID g_movie_dev;

static void movie_fit(mciSendCommandA_t real, MCIDEVICEID dev, HWND par, const char *name)
{
    MCI_DGV_RECT_PARMS w; MCI_DGV_PUT_PARMS pp; int mw, mh, dw, dh;
    memset(&w, 0, sizeof w);
    if (real(dev, MCI_WHERE, MCI_DGV_WHERE_SOURCE | MCI_WAIT, (DWORD_PTR)&w) || w.rc.right <= 0 || w.rc.bottom <= 0)
        return;
    geom();
    mw = w.rc.right; mh = w.rc.bottom;
    if (mw * g_vh <= mh * g_vw) { dh = g_vh; dw = mw * g_vh / mh; }     /* fit inside the game, keep shape */
    else { dw = g_vw; dh = mh * g_vw / mw; }
    SetWindowPos(par, NULL, g_ox + (g_vw - dw) / 2, g_oy + (g_vh - dh) / 2, dw, dh, SWP_NOZORDER | SWP_NOACTIVATE);
    memset(&pp, 0, sizeof pp);
    pp.rc.right = dw; pp.rc.bottom = dh;                                 /* MCI rects: right/bottom = size */
    real(dev, MCI_PUT, MCI_DGV_PUT_WINDOW | MCI_DGV_RECT | MCI_WAIT, (DWORD_PTR)&pp);
    real(dev, MCI_PUT, MCI_DGV_PUT_DESTINATION | MCI_DGV_RECT | MCI_WAIT, (DWORD_PTR)&pp);
    g_movie_dev = dev;
    logf("movie '%s' %dx%d: shown at %dx%d over the game instead of the old full-screen video mode", name, mw, mh, dw, dh);
}

static MCIERROR WINAPI h_mciSendCommandA(MCIDEVICEID id, UINT msg, DWORD_PTR fl, DWORD_PTR parm)
{
    static mciSendCommandA_t real;
    MCIERROR r;
    if (!real) real = (mciSendCommandA_t)GetProcAddress(GetModuleHandleA("winmm.dll"), "mciSendCommandA");
    if (!real) return MCIERR_INTERNAL;
    if (msg == MCI_PLAY && id && id == g_movie_dev && (fl & MCI_MCIAVI_PLAY_FULLSCREEN)) {
        MCI_DGV_WINDOW_PARMSA wp;
        fl &= ~MCI_MCIAVI_PLAY_FULLSCREEN;
        memset(&wp, 0, sizeof wp);
        wp.nCmdShow = SW_SHOW;
        real(id, MCI_WINDOW, MCI_DGV_WINDOW_STATE | MCI_WAIT, (DWORD_PTR)&wp);
    }
    if (msg == MCI_PLAY && id && id == g_movie_dev) {
        /* While the movie plays, the shell stops it when GetAsyncKeyState(Esc, left or right button) & 1,
           "pressed since the last check" (MAGIC.EXE 0x4ea778). The click on the button that started the
           movie is such a press, so the movie stopped at the first check, 0.35 s in. Checking the keys
           here forgets presses from before the movie; a click or Esc during it still stops it. */
        GetAsyncKeyState(VK_ESCAPE); GetAsyncKeyState(VK_LBUTTON); GetAsyncKeyState(VK_RBUTTON);
    }
    if (msg == MCI_CLOSE && id == g_movie_dev) g_movie_dev = 0;
    r = real(id, msg, fl, parm);
    if (!r && msg == MCI_OPEN && (fl & MCI_DGV_OPEN_PARENT) && parm) {
        MCI_DGV_OPEN_PARMSA *op = (MCI_DGV_OPEN_PARMSA *)parm;
        HWND par = op->hWndParent; RECT wr;
        if (par && is_toplevel(par) && GetWindowRect(par, &wr) && (wr.right - wr.left < 2 || wr.bottom - wr.top < 2))
            movie_fit(real, op->wDeviceID, par,
                      op->lpstrElementName && !IS_INTRESOURCE(op->lpstrElementName) ? op->lpstrElementName : "");
    }
    return r;
}

/* MAGVID.DLL (World's ending movie and Wiz Stats' animations, through statwin.dll) reads each video
   frame with AVIStreamRead and decodes it with ICDecompressEx without saying how long the frame is:
   the decoder learns the size here (iv41vfw.c). One of its reads asks for no byte count, so this asks
   for one itself. */
typedef HRESULT (WINAPI *AVIStreamRead_t)(void *, LONG, LONG, LPVOID, LONG, LONG *, LONG *);
static HRESULT WINAPI h_AVIStreamRead(void *pavi, LONG start, LONG samples, LPVOID buf, LONG cb, LONG *pbytes, LONG *psamples)
{
    static AVIStreamRead_t real;
    LONG bytes = 0;
    HRESULT r;
    if (!real) real = (AVIStreamRead_t)GetProcAddress(GetModuleHandleA("avifil32.dll"), "AVIStreamRead");
    if (!real) return E_FAIL;
    r = real(pavi, start, samples, buf, cb, pbytes ? pbytes : &bytes, psamples);
    if (r == S_OK && buf) iv41_frame_read(buf, pbytes ? *pbytes : bytes);
    return r;
}

/* ---------- hooks: work area, printer ---------- */
static BOOL WINAPI h_SystemParametersInfoA(UINT a, UINT p, PVOID v, UINT w)
{
    if (a == SPI_GETWORKAREA && v) {                 /* the virtual screen has no taskbar */
        RECT *r = (RECT *)v; geom();
        r->left = r->top = 0; r->right = g_vw; r->bottom = g_vh;
        return TRUE;
    }
    return SystemParametersInfoA(a, p, v, w);
}

/* The Director player behind the tutorial asks the default printer for an information context at
   start-up; a network printer can take half a minute to answer. The tutorial never prints. */
static HDC WINAPI h_CreateICA(LPCSTR drv, LPCSTR dev, LPCSTR port, const DEVMODEA *dm)
{
    DWORD t; HDC r;
    if (drv && !_stricmp(drv, "DISPLAY")) return CreateICA(drv, dev, port, dm);
    if (g_is_tutorial) {
        if (first_time(_ReturnAddress(), 0)) logf("CreateICA for printer '%s' skipped in the tutorial (it never prints)", dev ? dev : "");
        SetLastError(ERROR_INVALID_PRINTER_NAME);
        return NULL;
    }
    t = GetTickCount();
    r = CreateICA(drv, dev, port, dm);
    logf("CreateICA('%s', '%s') took %lu ms", drv ? drv : "", dev ? dev : "", GetTickCount() - t);
    return r;
}

/* The same player first asks for the default printer's settings (PrintDlg with PD_RETURNDEFAULT),
   which waits on the printer as well: about 48 s with a network printer on the test machine. */
typedef BOOL (WINAPI *PrintDlgA_t)(LPPRINTDLGA);
static BOOL WINAPI h_PrintDlgA(LPPRINTDLGA pd)
{
    static PrintDlgA_t real; DWORD t; BOOL r;
    if (!real) real = (PrintDlgA_t)GetProcAddress(GetModuleHandleA("comdlg32.dll"), "PrintDlgA");
    if (!real) return FALSE;
    if (g_is_tutorial && pd && (pd->Flags & PD_RETURNDEFAULT)) {
        if (first_time(_ReturnAddress(), 0)) logf("PrintDlgA(PD_RETURNDEFAULT) skipped in the tutorial (it never prints)");
        return FALSE;
    }
    t = GetTickCount();
    r = real(pd);
    logf("PrintDlgA(flags %08lx) took %lu ms -> %d", pd ? pd->Flags : 0, GetTickCount() - t, r);
    return r;
}

/* ---------- the tutorial's video check ---------- */
/* The tutorial's first script (checkDrive, Lingo bytecode inside TUTORIAL.EXE) looks for its first
   video, wiz01.avi, by opening it with FileIO, a 16-bit XObject that 32-bit Director can only load on
   Windows 95/98: "Script error: Handler not defined #FileIO". It looks next to the movie first, then
   in X:\Tutorial on every drive from C: to Z:. The same search is made here, and when the player
   reads that script from the file, each FileIO call becomes a jump to the branch the call would
   have chosen. The file on the disc is not changed. Bytecode used (Director 5):
     45 nn  pushsymb #mnew        44 nn  pushcons "read"     4c ll  getlocal (path)
     43 03  pusharglist 3         46 nn  pushvarref FileIO   58 01  objcallv4  -> FileIO(mnew, "read", path)
     52 08  setlocal myFile       4c 08 43 01 57 nn  objectp(myFile)    95 hh ll  jmpifz (not found)
     45 nn 42 01 41 08 58 nn      myFile(mDispose), then the found branch
   93 hh ll is jmp; jump distances count from the jump's own first byte. */
static int g_tut_videos;      /* 0 not looked yet, 1 next to the EXE, 'C'..'Z' in that drive's \Tutorial, -1 none */

static int tutorial_videos(void)
{
    char p[MAX_PATH + 16]; UINT em; DWORD drives; int c;
    if (g_tut_videos) return g_tut_videos;
    _snprintf_s(p, sizeof p, _TRUNCATE, "%swiz01.avi", g_exedir);
    if (GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES) return g_tut_videos = 1;
    em = SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX);
    drives = GetLogicalDrives();
    for (c = 'C'; c <= 'Z'; c++) {
        if (!(drives & (1u << (c - 'A')))) continue;
        sprintf(p, "%c:\\Tutorial\\wiz01.avi", c);
        if (GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES) break;
    }
    SetErrorMode(em);
    return g_tut_videos = c <= 'Z' ? c : -1;
}

static int hexval(char c) { return c <= '9' ? c - '0' : (c | 0x20) - 'a' + 10; }

static int bytes_match(const BYTE *b, const char *pat)          /* pat: hex bytes, ?? = any */
{
    for (; *pat; pat += pat[2] ? 3 : 2, b++)
        if (pat[0] != '?' && *b != hexval(pat[0]) * 16 + hexval(pat[1])) return 0;
    return 1;
}

static void put_jmp(BYTE *at, int to)  { at[0] = 0x93; at[1] = (BYTE)(to >> 8); at[2] = (BYTE)to; }

static void tutorial_fix_script(BYTE *buf, DWORD n)
{
    static const char call[] = "45 ?? 44 ?? 4c ?? 43 03 46 ?? 58 01 52 08 4c 08 43 01 57 ?? 95 ?? ??";
    static const char dispose[] = "45 ?? 42 01 41 08 58 ??";
    static const char loop[] = "41 43 52 10 4c 10 41 5a 0d";    /* repeat with i = 67 to 90 ("C" to "Z") */
    static int logged[2], shift_logged;
    BYTE *p = buf, *end = buf + n, *q;
    while ((p = memchr(p, 0x45, end - p)) != NULL && end - p >= 0x1f) {
        int notfound, where, second;
        if (!bytes_match(p, call) || !bytes_match(p + 0x17, dispose)) { p++; continue; }
        notfound = 0x14 + ((p[0x15] << 8) | p[0x16]);
        second = p[5] != 0;                          /* the first call opens the movie's own folder (local 0) */
        where = tutorial_videos();
        if (!second) {
            put_jmp(p, where == 1 ? 0x1f : notfound);
        } else if (where > 1) {
            for (q = p - 1; q >= buf && q > p - 0x40 && !bytes_match(q, loop); q--) { }
            if (q >= buf && q > p - 0x40) {
                q[1] = (BYTE)where;
                put_jmp(p, 0x1f);
                /* found on another drive, the tutorial also sets didVid to switch the screen to 640x480
                   through screen.x32 and DirectDraw, and puts its window at 0,0: in a window it keeps
                   the desktop's mode and its stage centred, as when it runs from the CD */
                if (q - 4 >= buf && bytes_match(q - 4, "41 01 4f ??")) q[-3] = 0;
            } else put_jmp(p, notfound);
        } else {
            put_jmp(p, notfound);
        }
        if (!logged[second]++)
            logf("tutorial: its video check (FileIO, a 16-bit XObject) answered here, %s call: %s", second ? "drive" : "own folder",
                 where == 1 ? "videos are next to the tutorial" : where > 1 ? "videos found on another drive" : "no videos found");
        p += 0x1f;
    }
    /* "if the shiftDown then set didVid = not didVid": Shift held at the start would ask for 640x480
       too (refused below, but the tutorial's window would then sit in the corner): jump over it */
    for (p = buf; (p = memchr(p, 0x43, end - p)) != NULL && end - p >= 12; p++)
        if (bytes_match(p, "43 00 66 ?? 95 00 08 49 ?? 14 4f ??")) {
            put_jmp(p, 12);
            if (!shift_logged++) logf("tutorial: its Shift key switch to 640x480 turned off");
        }
}

static BOOL WINAPI h_ReadFile(HANDLE f, LPVOID buf, DWORD n, LPDWORD got, LPOVERLAPPED ov)
{
    BOOL r = ReadFile(f, buf, n, got, ov);
    if (g_is_tutorial && r && !ov && got && *got >= 0x1f) tutorial_fix_script((BYTE *)buf, *got);
    return r;
}

static UINT WINAPI h__lread(HFILE f, LPVOID buf, UINT n)
{
    UINT r = _lread(f, buf, n);
    if (g_is_tutorial && r != HFILE_ERROR && r >= 0x1f) tutorial_fix_script((BYTE *)buf, r);
    return r;
}

/* screen.x32, the tutorial's Xtra, switches the real screen to 640x480 through DirectDraw (when the
   tutorial runs from a hard disk, or with Shift held at its start). It runs in a window here: no
   DirectDraw for it, so the display mode stays. Nothing in the game itself uses DirectDraw. */
typedef HRESULT (WINAPI *DirectDrawCreate_t)(GUID *, void **, void *);   /* IUnknown *outer */
static HRESULT WINAPI h_DirectDrawCreate(GUID *g, void **dd, void *outer)
{
    static DirectDrawCreate_t real;
    if (g_is_tutorial) {
        if (first_time(_ReturnAddress(), 0)) logf("DirectDrawCreate refused in the tutorial (it would change the screen's display mode)");
        if (dd) *dd = NULL;
        return E_FAIL;
    }
    if (!real) real = (DirectDrawCreate_t)GetProcAddress(LoadLibraryA("ddraw.dll"), "DirectDrawCreate");
    return real ? real(g, dd, outer) : E_FAIL;
}

/* ---------- hooks: registry (Windows 95 values, product flags) ---------- */
/* At start MAGIC.EXE, shandalar.exe and deckdll.dll read ProductId and FirstInstallDateTime from
   HKLM\SOFTWARE\Microsoft\Windows\CurrentVersion, where Windows 95 kept them. Windows NT keeps
   neither there, and without them the programs exit at once. The product flags (SerialNumber in
   HKLM\SOFTWARE\MicroProse\Magic: The Gathering, encoded with those two values) were written by the
   Spells of the Ancients and Duels of the Planeswalkers installers, which cannot run here.
   When Windows has no such value, the game is given one: fixed stand-ins for the two Windows 95
   values, and for SerialNumber the flags those installers wrote, for each of their discs found in a
   CD drive when the game first asks ([discs] spells= and duels= in the INI: auto, 1 or 0). Spells of
   the Ancients brings Sealed Deck and its cards; the game's own CD check still wants the disc when
   they are used. Real values, where Windows has them, are left alone. */
#define PRODUCT_ID "MTG95-000-0000000-00000"
static const BYTE FIRST_INSTALL[4] = { 0x00, 0x00, 0x56, 0x22 };   /* DOS time: 1997-02-22, the 1.0 build */
#define FAKE_MPS ((HKEY)(ULONG_PTR)0x6D746735)   /* stands for the missing MicroProse key; odd, so never a real handle */
enum { KEY_WINCV = 1, KEY_MPS = 2 };
#define MAXKEYS 32
static HKEY g_keyh[MAXKEYS];
static int g_keyk[MAXKEYS];

static int which_key(HKEY root, LPCSTR sub)
{
    if (root != HKEY_LOCAL_MACHINE || !sub) return 0;
    while (*sub == '\\') sub++;
    if (!_stricmp(sub, "SOFTWARE\\Microsoft\\Windows\\CurrentVersion")) return KEY_WINCV;
    if (!_stricmp(sub, "SOFTWARE\\MicroProse\\Magic: The Gathering")) return KEY_MPS;
    return 0;
}

static void key_set(HKEY h, int kind)     /* kind 0: forget H */
{
    int i, free_at = -1;
    EnterCriticalSection(&g_cs);
    for (i = 0; i < MAXKEYS; i++) {
        if (g_keyh[i] == h) { g_keyh[i] = kind ? h : NULL; g_keyk[i] = kind; free_at = -2; break; }
        if (!g_keyh[i] && free_at == -1) free_at = i;
    }
    if (kind && free_at >= 0) { g_keyh[free_at] = h; g_keyk[free_at] = kind; }
    LeaveCriticalSection(&g_cs);
}

static int key_kind(HKEY h)
{
    int i, k = 0;
    if (h == FAKE_MPS) return KEY_MPS;
    EnterCriticalSection(&g_cs);
    for (i = 0; i < MAXKEYS; i++) if (g_keyh[i] == h) { k = g_keyk[i]; break; }
    LeaveCriticalSection(&g_cs);
    return k;
}

/* the two Windows 95 values as the game sees them: Windows' own if it has them, else the stand-ins */
static void win95_values(char *pid, DWORD cap, DWORD *first)
{
    HKEY k; DWORD t, n; BYTE b[4];
    lstrcpynA(pid, PRODUCT_ID, cap);
    memcpy(first, FIRST_INSTALL, 4);
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Windows\\CurrentVersion", 0, KEY_QUERY_VALUE, &k)) return;
    n = cap - 1;
    if (RegQueryValueExA(k, "ProductId", NULL, &t, (BYTE *)pid, &n) || !n || !pid[0]) lstrcpynA(pid, PRODUCT_ID, cap);
    else pid[n < cap ? n : cap - 1] = 0;
    n = 4;
    if (!RegQueryValueExA(k, "FirstInstallDateTime", NULL, &t, b, &n) && n == 4) memcpy(first, b, 4);
    RegCloseKey(k);
}

/* SerialNumber, as the Spells of the Ancients and Duels setups wrote it (SencLib's WriteProgramFlags):
   12 bytes, the flags and their bit-reverse each masked with keys from the two Windows 95 values, then
   a checksum. Checked against the game's reader at magic.exe 0x43d5ec. */
static DWORD rol32(DWORD x, int n) { return x << n | x >> (32 - n); }
static DWORD ror32(DWORD x, int n) { return x >> n | x << (32 - n); }
static DWORD bitrev32(DWORD x) { DWORD r = 0; int i; for (i = 0; i < 32; i++, x >>= 1) r = r << 1 | (x & 1); return r; }
static DWORD nibsum(DWORD a, DWORD b) { DWORD s = 0; int i; for (i = 0; i < 32; i += 8) s += (a >> i & 15) + (b >> i & 15); return s; }

static void serial_keys(const char *pid, DWORD *p0, DWORD *p1)
{
    BYTE b[64]; size_t n = strlen(pid), i = 0;
    if (n > 48) { pid += n - 48; n = 48; }
    memcpy(b, pid, n);
    while (n < 16) b[n++] = b[i++];              /* short IDs are padded with their own characters */
    memcpy(p0, b + n - 8, 4); memcpy(p1, b + n - 4, 4);
}

static void serial_encode(DWORD flags, const char *pid, DWORD first, BYTE out[12])
{
    DWORD p0, p1, v[3];
    serial_keys(pid, &p0, &p1);
    v[0] = flags ^ rol32(first, 6) ^ p0;
    v[1] = bitrev32(flags) ^ ror32(first, 6) ^ p1;
    v[2] = nibsum(v[0], v[1]) ^ first;
    memcpy(out, v, 12);
}

/* the flags in a SerialNumber Windows already has; FALSE if it does not check out */
static BOOL serial_decode(const BYTE in[12], const char *pid, DWORD first, DWORD *flags)
{
    DWORD p0, p1, v[3], f;
    serial_keys(pid, &p0, &p1);
    memcpy(v, in, 12);
    f = v[0] ^ rol32(first, 6) ^ p0;
    if (v[1] != (bitrev32(f) ^ ror32(first, 6) ^ p1) || v[2] != (nibsum(v[0], v[1]) ^ first)) return FALSE;
    *flags = f;
    return TRUE;
}

/* the product flags the game last read (ours or Windows'), for the CD drive choice below; ~0 not known */
#define FLAGS_UNKNOWN 0xFFFFFFFFu
static volatile LONG g_game_flags = (LONG)FLAGS_UNKNOWN;

static int ini_disc(const char *key)          /* -1 auto, 0 off, 1 on */
{
    char v[16];
    GetPrivateProfileStringA("discs", key, "auto", v, sizeof v, g_ini);
    return !_stricmp(v, "auto") ? -1 : atoi(v) != 0;
}

/* which Magic disc is in drive C, the way the game's CdTools.dll tells them apart: a CD whose label
   starts with "MTG", plus a marker file. 0 none, 1 the original, 2 Spells of the Ancients, 3 Duels. */
enum { DISC_NONE, DISC_ORIGINAL, DISC_SOTA, DISC_DOTP };
static const char *const DISC_NAME[] = { "no Magic disc", "the original disc", "Spells of the Ancients", "Duels of the Planeswalkers" };

static int magic_disc(char c)
{
    char root[4] = { c, ':', '\\', 0 }, label[64] = "", f[40]; int k = DISC_NONE;
    UINT em = SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX);
    if (GetDriveTypeA(root) == DRIVE_CDROM && GetVolumeInformationA(root, label, sizeof label, NULL, NULL, NULL, NULL, 0) &&
        !_strnicmp(label, "MTG", 3)) {
        k = DISC_ORIGINAL;
        sprintf(f, "%c:\\DuelSounds\\Manaball.wav", c);
        if (GetFileAttributesA(f) != INVALID_FILE_ATTRIBUTES) k = DISC_SOTA;
        sprintf(f, "%c:\\DuelSounds\\Deep.wav", c);
        if (GetFileAttributesA(f) != INVALID_FILE_ATTRIBUTES) k = DISC_DOTP;
    }
    SetErrorMode(em);
    return k;
}

/* the product flags for the discs present: worked out once per process, when the game first asks */
static DWORD disc_flags(void)
{
    static int done; static DWORD flags;
    EnterCriticalSection(&g_cs);
    if (!done) {
        int sota = ini_disc("spells"), dotp = ini_disc("duels"); char found[96] = ""; char c;
        for (c = 'D'; c <= 'Z' && (sota < 0 || dotp < 0); c++) {
            int k = magic_disc(c);
            if (k == DISC_SOTA && sota < 0) { sota = 2; sprintf(found + strlen(found), " Spells of the Ancients in %c:", c); }
            if (k == DISC_DOTP && dotp < 0) { dotp = 2; sprintf(found + strlen(found), " Duels of the Planeswalkers in %c:", c); }
        }
        flags = (sota > 0 ? 0x400100 : 0) | (dotp > 0 ? 0x402800 : 0);
        logf("product flags %#lx (Spells of the Ancients %s, Duels of the Planeswalkers %s);%s", flags,
             sota == 2 ? "disc found" : sota == 1 ? "on in the INI" : sota == 0 ? "off in the INI" : "no disc",
             dotp == 2 ? "disc found" : dotp == 1 ? "on in the INI" : dotp == 0 ? "off in the INI" : "no disc",
             found[0] ? found : " no expansion disc in a CD drive");
        done = 1;
    }
    LeaveCriticalSection(&g_cs);
    return flags;
}

static LONG WINAPI h_RegOpenKeyExA(HKEY root, LPCSTR sub, DWORD opt, REGSAM sam, PHKEY out)
{
    LONG r = RegOpenKeyExA(root, sub, opt, sam, out); int kind = which_key(root, sub);
    if (!kind || !out) return r;
    if (r == ERROR_SUCCESS) key_set(*out, kind);
    else if (kind == KEY_MPS && r == ERROR_FILE_NOT_FOUND && disc_flags()) { *out = FAKE_MPS; r = ERROR_SUCCESS; }
    return r;
}

static LONG WINAPI h_RegOpenKeyA(HKEY root, LPCSTR sub, PHKEY out)
{
    LONG r = RegOpenKeyA(root, sub, out); int kind = which_key(root, sub);
    if (!kind || !out) return r;
    if (r == ERROR_SUCCESS) key_set(*out, kind);
    else if (kind == KEY_MPS && r == ERROR_FILE_NOT_FOUND && disc_flags()) { *out = FAKE_MPS; r = ERROR_SUCCESS; }
    return r;
}

static LONG WINAPI h_RegCloseKey(HKEY h)
{
    if (h == FAKE_MPS) return ERROR_SUCCESS;
    key_set(h, 0);
    return RegCloseKey(h);
}

static LONG WINAPI h_RegQueryValueExA(HKEY h, LPCSTR name, LPDWORD res, LPDWORD type, LPBYTE data, LPDWORD cb)
{
    int kind = key_kind(h); LONG r; const BYTE *v = NULL; DWORD vn = 0, vt = 0; BYTE ser[12]; char w[MAX_PATH + 16];
    r = h == FAKE_MPS ? ERROR_FILE_NOT_FOUND : RegQueryValueExA(h, name, res, type, data, cb);
    if (r == ERROR_SUCCESS && kind == KEY_MPS && name && !_stricmp(name, "SerialNumber") && data && cb && *cb >= 12) {
        DWORD flags, first; char pid[256];
        win95_values(pid, sizeof pid, &first);
        InterlockedExchange(&g_game_flags, serial_decode(data, pid, first, &flags) ? (LONG)flags : (LONG)FLAGS_UNKNOWN);
    }
    if (r != ERROR_FILE_NOT_FOUND || !kind || !name) return r;
    if (kind == KEY_WINCV && !_stricmp(name, "ProductId")) { v = (const BYTE *)PRODUCT_ID; vn = sizeof PRODUCT_ID; vt = REG_SZ; }
    else if (kind == KEY_WINCV && !_stricmp(name, "FirstInstallDateTime")) { v = FIRST_INSTALL; vn = 4; vt = REG_BINARY; }
    else if (kind == KEY_MPS && !_stricmp(name, "SerialNumber")) {
        DWORD flags = disc_flags(), first; char pid[256];
        if (!flags) return r;
        win95_values(pid, sizeof pid, &first);
        serial_encode(flags, pid, first, ser);
        if (data) InterlockedExchange(&g_game_flags, (LONG)flags);
        v = ser; vn = 12; vt = REG_BINARY;
    }
    if (!v) return r;
    if (first_time(_ReturnAddress(), 9))
        logf("%s from %s: Windows has none, the game gets %s", name, who(_ReturnAddress(), w),
             vt == REG_SZ ? "a stand-in" : kind == KEY_MPS ? "the flags of the discs found" : "a stand-in");
    if (type) *type = vt;
    if (!cb) return data ? ERROR_INVALID_PARAMETER : ERROR_SUCCESS;
    if (data && *cb < vn) { *cb = vn; return ERROR_MORE_DATA; }
    if (data) memcpy(data, v, vn);
    *cb = vn;
    return ERROR_SUCCESS;
}

/* ---------- hooks: files ---------- */
/* Windows 95 accepted CreateFileMapping with SEC_COMMIT and no page protection (the art loaders in
   magic.exe, shandalar.exe and deckdll.dll do that, mapping a file they opened for reading); NT
   refuses it, and the main menu's art does not load. Such a mapping gets the protection that fits:
   read-only for a file, read-write for the page file. */
static HANDLE WINAPI h_CreateFileMappingA(HANDLE f, LPSECURITY_ATTRIBUTES sa, DWORD prot, DWORD hi, DWORD lo, LPCSTR name)
{
    if (!(prot & 0xFF)) {
        DWORD fixed = prot | (f == INVALID_HANDLE_VALUE ? PAGE_READWRITE : PAGE_READONLY);
        char w[MAX_PATH + 16];
        if (first_time(_ReturnAddress(), 10))
            logf("CreateFileMappingA from %s: protection %#lx has no page access, using %#lx", who(_ReturnAddress(), w), prot, fixed);
        prot = fixed;
    }
    return CreateFileMappingA(f, sa, prot, hi, lo, name);
}

/* magic.exe's .bmp loader (0x4945ad, used for the art of every menu page) puts each picture in a
   page-file mapping and hands it to CreateDIBSection, but closes the mapping only when that fails.
   Each picture loaded left a handle and its memory (about 260 KB of commit a page change, for as
   long as the game runs). The bitmap's view keeps the mapping alive, as the game's other loader
   (0x4856b5) counts on when it closes its mapping straight away; so after these two calls succeed,
   the handle is closed here. The return addresses of those calls: */
static void *g_dib_close[2];

static HBITMAP WINAPI h_CreateDIBSection(HDC dc, const BITMAPINFO *bi, UINT usage, void **bits, HANDLE sec, DWORD off)
{
    HBITMAP r = CreateDIBSection(dc, bi, usage, bits, sec, off);
    void *ra = _ReturnAddress();
    if (r && sec && (ra == g_dib_close[0] || ra == g_dib_close[1])) CloseHandle(sec);
    return r;
}

static void magic_dib_fix(BYTE *b, DWORD size)
{
    static const BYTE call[] = { 0x8B, 0x45, 0xE4, 0x50, 0x8D, 0x45, 0xF4, 0x50, 0x6A, 0x00, 0x8B, 0x45, 0xE8, 0x50,
                                 0x8B, 0x45, 0xE0, 0x50, 0xFF, 0x15, 0xEC, 0x07, 0x95, 0x00 },     /* section [ebp-1Ch] */
        on_fail[] = { 0x8B, 0x45, 0xE4, 0x50, 0xFF, 0x15, 0x54, 0x09, 0x95, 0x00 };           /* CloseHandle([ebp-1Ch]) */
    if (b != (BYTE *)0x400000 || size < 0x95000 || memcmp(b + 0x947df, call, sizeof call) ||
        memcmp(b + 0x94801, call, sizeof call) || memcmp(b + 0x948be, on_fail, sizeof on_fail)) return;
    g_dib_close[0] = b + 0x947f7; g_dib_close[1] = b + 0x94819;
    logf("menu art: its loader's page-file mappings are closed once the picture is made (they were never closed)");
}

/* The game takes "the CD" to be the first CD drive from D: on: for the expansion disc checks
   (magic.exe 0x50ae49 and World, through CdTools' IsCDDrive) and for the files it reads from the disc.
   Behind an empty drive (a PC with a DVD drive and a mounted disc image, or two images) it looks in
   the wrong drive and asks for the disc for ever. So while some drive holds a Magic disc, the game
   sees only that one as a CD drive; the others look absent to it. With several, it is the disc the
   game's check will want: with the Duels flag (0x800) it checks only for the Duels disc, else with the
   Spells of the Ancients flag (0x100) only for that disc (a Duels disc fails that check: it has no
   DuelSounds\Manaball.wav), else for none. Every Magic disc has the Sound and StatWin files the game
   reads. Checked again at most every 2 seconds, so a swapped disc counts. */
static char best_disc_drive(int *kind)
{
    static DWORD at; static char best; static int bestk, cached_want = -1;
    char c, r; int k, want; DWORD flags = (DWORD)g_game_flags;
    want = flags == FLAGS_UNKNOWN ? DISC_NONE : flags & 0x800 ? DISC_DOTP : flags & 0x100 ? DISC_SOTA : DISC_ORIGINAL;
    EnterCriticalSection(&g_cs);
    if (!at || GetTickCount() - at > 2000 || want != cached_want) {
        char was = best; int score = 0, s;
        best = 0; bestk = DISC_NONE;
        for (c = 'D'; c <= 'Z'; c++)
            if ((k = magic_disc(c)) && (s = k + (k == want ? 10 : 0)) > score) { score = s; bestk = k; best = c; }
        at = GetTickCount() | 1; cached_want = want;
        if (best != was) {
            if (best) logf("CD drives: the game sees only %c: (%s) as its CD drive%s", best, DISC_NAME[bestk],
                           want == DISC_NONE ? "" : bestk == want ? ", the disc its product flags call for" : "");
            else logf("CD drives: no Magic disc in any drive, the game sees them all");
        }
    }
    r = best; k = bestk;
    LeaveCriticalSection(&g_cs);
    if (kind) *kind = k;
    return r;
}

static UINT WINAPI h_GetDriveTypeA(LPCSTR root)
{
    UINT t = GetDriveTypeA(root); char best, c;
    if (t != DRIVE_CDROM || !root || !root[0] || root[1] != ':') return t;
    c = root[0] >= 'a' && root[0] <= 'z' ? (char)(root[0] - 32) : root[0];
    best = best_disc_drive(NULL);
    return best && c != best ? DRIVE_NO_ROOT_DIR : t;
}

/* ---------- World's map speed ---------- */
/* World's map loop (shandalar.exe 1.3, 0x55e05a-0x55e115) means to wait until clock() - last >= 60 ms,
   but its back-jump lands on "last = 0", so it never waits: on today's PCs the map runs many times too
   fast. The jump is pointed one instruction further on, so last is kept (the same one-byte fix as in
   rlerrr's patch, found here independently), and the wait sleeps 1 ms per check instead of keeping a
   CPU core busy. Applied only where the bytes are exactly the 1.3 ones. */
static const BYTE *g_limiter_ret;        /* return address of the wait's clock() call */

static long __cdecl h_clock(void)
{
    static long (__cdecl *real)(void);
    if (!real) real = (long (__cdecl *)(void))GetProcAddress(GetModuleHandleA("msvcrt.dll"), "clock");
    if (g_limiter_ret && (const BYTE *)_ReturnAddress() == g_limiter_ret) Sleep(1);
    return real ? real() : (long)GetTickCount();
}

/* World's mouse poll (shandalar.exe 0x46eca4): copies the buttons and position into 0x7898f0..f8.
   Its menus (encounters, towns, ...) wait for a click by calling it, through the menu routine at
   0x412c37, in a loop that never pauses: some 200,000 times a second, a whole CPU core. The map polls
   3 times a frame (16 frames a second) and duels not at all. So when a poll comes less than 2 ms of
   the game's own work after the one before, more than 20 times in a row, it first sleeps 1 ms: a
   waiting menu polls about 1,000 times a second, and nothing that does work between polls slows. */
static BYTE *g_world;                  /* shandalar.exe's base, once the bytes checked out */
#define WRVA(r) (g_world + (r))
#define POLLSTATS 0                    /* 1: log the polls a second for each caller, every 3 s */
#if POLLSTATS
static struct { const void *ret; LONG n; } g_ps[16];
static DWORD g_ps_at;
#endif

/* A routine a waiting screen calls in a loop: when a call comes less than 2 ms of the game's own work
   after the one before, more than 20 times in a row, it sleeps 1 ms first. */
typedef struct { const char *what; DWORD tid; LONGLONG last_end; int streak, told; } Spin;

static void spin_enter(Spin *s)
{
    static LARGE_INTEGER freq; LARGE_INTEGER now; DWORD me = GetCurrentThreadId();
    if (!freq.QuadPart) QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&now);
    if (me != s->tid) { s->tid = me; s->streak = 0; }
    else if (s->last_end && (now.QuadPart - s->last_end) * 500 < freq.QuadPart) {
        if (++s->streak > 20) {
            if (!s->told) { s->told = 1; logf("%s is called without pause; each call now waits 1 ms", s->what); }
            Sleep(1);
        }
    } else s->streak = 0;
}

static void spin_leave(Spin *s)
{
    LARGE_INTEGER now; QueryPerformanceCounter(&now); s->last_end = now.QuadPart;
}

/* The Tutorial's first note ("Running the tutorial off of the CD may result in reduced performance")
   waits for its O.K. or Cancel in a Lingo loop, "repeat while the mouseUp". Each pass asks Director's
   button check (TUTORIAL.EXE 0x404d80: GetAsyncKeyState for the left button, then the right) with
   nothing in between: a whole CPU core for as long as the note is up. Hooked in the Tutorial only, the
   check gets the same pause as World's waits. A click is still seen: GetAsyncKeyState also reports a
   press made since the last check. */
static SHORT WINAPI h_GetAsyncKeyState(int vk)
{
    static Spin spin = { "the Tutorial's mouse button check" };
    static int period;
    SHORT r;
    if (!g_is_tutorial) return GetAsyncKeyState(vk);
    spin_enter(&spin);
    if (spin.told && !period) { period = 1; timeBeginPeriod(1); }   /* so a 1 ms sleep is about 1 ms */
    r = GetAsyncKeyState(vk);
    spin_leave(&spin);
    return r;
}

/* Message loops that never wait. During a duel, magic.exe's window thread (0x4da5a3) checks whether
   the duel thread has finished and calls PeekMessage, over and over, with nothing in between: a
   whole CPU core for the length of every duel (on a 1997 PC as well). When PeekMessage finds no
   message, less than 2 ms of the game's own work after it last found none, more than 20 times in a
   row, the thread now waits for up to 1 ms first; a message (a click, a key, the duel thread's
   word) ends the wait at once. Any loop that does real work between calls is not touched.
   The Wiz Stats screen (statwin.dll) has the same effect another way: its window answers WM_PAINT
   by invalidating itself again (0x10001eb7) and draws elsewhere, so its loop gets some 78,000
   WM_PAINTs a second. A WM_PAINT that comes back that fast counts as "no message" here: before it
   is handed over, the thread waits for up to 1 ms for any other message.
   [fixes] msgloop=0 turns this off. */
static int g_peek_fix = -1;
static int fix_on(const char *name);

static BOOL WINAPI h_PeekMessageA(LPMSG m, HWND h, UINT lo, UINT hi, UINT rm)
{
    static LARGE_INTEGER freq;
    BOOL r = PeekMessageA(m, h, lo, hi, rm); TState *t; LARGE_INTEGER now;
    int paint = r && m && m->message == WM_PAINT && (rm & PM_REMOVE);
    if (r && !paint) return r;
    if (g_peek_fix < 0) g_peek_fix = fix_on("msgloop");
    if (!g_peek_fix) return r;
    t = thread_state();
    if (!freq.QuadPart) QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&now);
    if (t->peek_last && (now.QuadPart - t->peek_last) * 500 < freq.QuadPart) {
        if (++t->peek_streak > 20) {
            char w[MAX_PATH + 16];
            if (first_time(_ReturnAddress(), paint ? 12 : 11))
                logf(paint ? "a message loop in %s gets a window's WM_PAINT again and again without pause; it now waits up to 1 ms for other messages first"
                           : "a message loop in %s finds no messages without pause; it now waits for the next one (up to 1 ms)", who(_ReturnAddress(), w));
            /* a window that still needs painting would end a wait on QS_PAINT at once, and so would a
               timer: WM_PAINT comes before WM_TIMER, so in a paint storm a timer is always due */
            MsgWaitForMultipleObjectsEx(0, NULL, 1, paint ? QS_ALLINPUT & ~(QS_PAINT | QS_TIMER) : QS_ALLINPUT, MWMO_INPUTAVAILABLE);
            QueryPerformanceCounter(&now);
        }
    } else t->peek_streak = 0;
    t->peek_last = now.QuadPart;
    return r;
}

static int __cdecl h_mouse_poll(void)
{
    static Spin spin = { "World's mouse poll" };
    LONG *out = (LONG *)WRVA(0x3898f0);
    spin_enter(&spin);
#if POLLSTATS
    {
        const void *ra = _ReturnAddress(); int i; DWORD now = timeGetTime();
        EnterCriticalSection(&g_cs);
        for (i = 0; i < 16; i++) if (g_ps[i].ret == ra || !g_ps[i].ret) { g_ps[i].ret = ra; g_ps[i].n++; break; }
        if (!g_ps_at) g_ps_at = now;
        if (now - g_ps_at >= 3000) {
            char line[512] = "mouse polls a second:"; char w[MAX_PATH + 16];
            for (i = 0; i < 16 && g_ps[i].ret; i++) {
                sprintf(line + strlen(line), " %s %ld;", who(g_ps[i].ret, w), g_ps[i].n * 1000 / (LONG)(now - g_ps_at));
                g_ps[i].ret = NULL; g_ps[i].n = 0;
            }
            logf("%s", line);
            g_ps_at = now;
        }
        LeaveCriticalSection(&g_cs);
    }
#endif
    if (*(LONG *)WRVA(0x186494)) {
        out[0] = ((int (__cdecl *)(void))WRVA(0x178c60))() | *(LONG *)WRVA(0x586d94);
        out[1] = *(LONG *)WRVA(0x586d9c);
        out[2] = *(LONG *)WRVA(0x586d98);
    } else out[0] = out[1] = out[2] = 0;
    spin_leave(&spin);
    return out[2];
}

static void world_poll_fix(BYTE *b)
{
    static const BYTE poll[] = {
        0x55, 0x8B, 0xEC, 0x53, 0x56, 0x57, 0x83, 0x3D, 0x94, 0x64, 0x58, 0x00, 0x00, 0x0F, 0x84, 0x29, 0x00, 0x00, 0x00,
        0xE8, 0xA4, 0x9F, 0x10, 0x00, 0x0B, 0x05, 0x94, 0x6D, 0x98, 0x00, 0xA3, 0xF0, 0x98, 0x78, 0x00,
        0xA1, 0x9C, 0x6D, 0x98, 0x00, 0xA3, 0xF4, 0x98, 0x78, 0x00, 0xA1, 0x98, 0x6D, 0x98, 0x00, 0xA3, 0xF8, 0x98, 0x78, 0x00 };
    BYTE *f = b + 0x6eca4; DWORD old;
    if (b != (BYTE *)0x400000 || memcmp(f, poll, sizeof poll)) return;     /* the code above has the addresses built in */
    if (!VirtualProtect(f, 6, PAGE_EXECUTE_READWRITE, &old)) return;
    g_world = b;
    f[0] = 0xE9; *(LONG *)(f + 1) = (LONG)((BYTE *)h_mouse_poll - (f + 5)); f[5] = 0x90;
    VirtualProtect(f, 6, old, &old);
    FlushInstructionCache(GetCurrentProcess(), f, 6);
    timeBeginPeriod(1);                  /* so a 1 ms sleep is about 1 ms */
    logf("World: mouse poll routed through mtg95 (menus that wait for a click pause between polls)");
}

/* World's button routine (shandalar.exe 0x5003b7, called by every button screen with the mouse
   position and the button latch, 1 while the left button is held) draws the button under the mouse
   "pressed" on every call while the button is held, and that drawing runs the button's action. So a
   held button acts once per pass of the screen's loop: on a 1997 PC a click bought food once or
   twice, here an ordinary click bought it 7 times (rlerrr's open "buying food repeats" issue). Now a
   press acts at once, then, while held, after 500 ms and every 150 ms after that, like a key's
   auto-repeat; between those moments the routine is told the button is up, and the button keeps the
   pressed look it was last drawn with. The latch is used for nothing else there. */
typedef int (__cdecl *buttons_t)(int x, int y, int latch);
static buttons_t g_buttons_real;       /* the routine's first instructions, then a jump to the rest */

static int __cdecl h_buttons(int x, int y, int latch)
{
    static DWORD next; static int held; static Spin spin = { "World's button routine" };
    DWORD now; int r;
    spin_enter(&spin);                 /* some screens (World's start menu) call only this while they wait */
    now = timeGetTime();
    if (latch == 1) {
        if (!held) { held = 1; next = now + 500; }                 /* a new press acts now */
        else if ((LONG)(now - next) >= 0) next = now + 150;        /* held: repeats */
        else latch = 0;
    } else held = 0;
    r = g_buttons_real(x, y, latch);
    spin_leave(&spin);
    return r;
}

static void world_button_fix(BYTE *b)
{
    static const BYTE head[] = { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x20, 0x53, 0x56, 0x57, 0xC7, 0x05, 0xD8, 0x80, 0x5B, 0x00, 0x01, 0x00, 0x00, 0x00 };
    BYTE *f = b + 0x1003b7, *t; DWORD old;
    if (b != (BYTE *)0x400000 || memcmp(f, head, sizeof head)) return;
    if (!(t = (BYTE *)VirtualAlloc(NULL, 16, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE))) return;
    memcpy(t, f, 6);                                                /* push ebp; mov ebp,esp; sub esp,20h */
    t[6] = 0xE9; *(LONG *)(t + 7) = (LONG)((f + 6) - (t + 11));
    if (!VirtualProtect(f, 6, PAGE_EXECUTE_READWRITE, &old)) { VirtualFree(t, 0, MEM_RELEASE); return; }
    g_buttons_real = (buttons_t)t;
    f[0] = 0xE9; *(LONG *)(f + 1) = (LONG)((BYTE *)h_buttons - (f + 5)); f[5] = 0x90;
    VirtualProtect(f, 6, old, &old);
    FlushInstructionCache(GetCurrentProcess(), f, 6);
    logf("World: held buttons act once, then repeat after 500 ms every 150 ms");
}

/* World's key queue (shandalar.exe 0x41d192: the next key typed, or 0) is what its text boxes call
   while they wait. The "Enter Your Name" box of a new game measures and redraws the name on every
   pass without pause (a whole core, found in a test from an install folder with a space in its
   path); this gives it, and the other screens that read keys in a loop, the same pause. */
typedef int (__cdecl *wkey_t)(void);
static wkey_t g_key_real;

static int __cdecl h_world_key(void)
{
    static Spin spin = { "World's key queue" };
    int r;
    spin_enter(&spin);
    r = g_key_real();
    spin_leave(&spin);
    return r;
}

static void world_key_fix(BYTE *b)
{
    static const BYTE head[] = { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x04, 0x53, 0x56, 0x57, 0x83, 0x3D, 0x04, 0x18, 0x58, 0x00, 0x00 };
    BYTE *f = b + 0x1d192, *t; DWORD old;
    if (b != (BYTE *)0x400000 || memcmp(f, head, sizeof head)) return;
    if (!(t = (BYTE *)VirtualAlloc(NULL, 16, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE))) return;
    memcpy(t, f, 6);                                                /* push ebp; mov ebp,esp; sub esp,4 */
    t[6] = 0xE9; *(LONG *)(t + 7) = (LONG)((f + 6) - (t + 11));
    if (!VirtualProtect(f, 6, PAGE_EXECUTE_READWRITE, &old)) { VirtualFree(t, 0, MEM_RELEASE); return; }
    g_key_real = (wkey_t)t;
    f[0] = 0xE9; *(LONG *)(f + 1) = (LONG)((BYTE *)h_world_key - (f + 5)); f[5] = 0x90;
    VirtualProtect(f, 6, old, &old);
    FlushInstructionCache(GetCurrentProcess(), f, 6);
    logf("World: text boxes that wait for keys pause between passes");
}

/* FaceMaker (1.3) waits for clicks the same way: its loop over the buttons never pauses. Its "key
   waiting?" check (FaceMaker.exe 0x406590, return [0x40d084] != 0) is called once a pass of that
   loop and in its other waiting loops, so it gets the same pause. (Its held buttons already repeat
   on a timer.) */
static int __cdecl h_fm_key_waiting(void)
{
    static Spin spin = { "FaceMaker's key check" };
    int r;
    spin_enter(&spin);
    r = *(volatile LONG *)0x40d084 != 0;
    spin_leave(&spin);
    return r;
}

static void facemaker_fixes(BYTE *b)
{
    static const BYTE kbhit[] = { 0x83, 0x3D, 0x84, 0xD0, 0x40, 0x00, 0x01, 0x1B, 0xC0, 0x40, 0xC3 };
    BYTE *f = b + 0x6590; DWORD old;
    if (b != (BYTE *)0x400000 || memcmp(f, kbhit, sizeof kbhit)) return;
    if (!VirtualProtect(f, 5, PAGE_EXECUTE_READWRITE, &old)) return;
    f[0] = 0xE9; *(LONG *)(f + 1) = (LONG)((BYTE *)h_fm_key_waiting - (f + 5));
    VirtualProtect(f, 5, old, &old);
    FlushInstructionCache(GetCurrentProcess(), f, 5);
    timeBeginPeriod(1);
    logf("FaceMaker: its waiting loops pause between passes");
}

/* [fixes] <name>=0 in the INI turns one of the game-code fixes below off (for troubleshooting). */
static int fix_on(const char *name)
{
    return GetPrivateProfileIntA("fixes", name, 1, g_ini) != 0;
}

/* World (1.3), RunTownServicesMenu 0x4ef1ea, first visit to a village: when none of 1000 random
   towns suits as a quest destination and the village has status bit 1, the destination becomes
   -1 (0x4ef49c). At 0x4ef5bd the game skips its colour pick only for quest type 1; otherwise it
   reads the map tile of town slot -1 (unrelated globals before the array at 0x789944) and loops
   colour = rand(5) + 1 until that tile's colour mask has it (0x4ef604..0x4ef624), with no limit:
   a mask without colour bits hangs World on the village picture. With no destination the colour
   pick and the amulet check after it are skipped (what the SDL3 port of the game does). */
static __declspec(naked) void town_quest_colour(void)
{
    __asm {
        cmp dword ptr ds:[0x5B7E38], -1     ; pending quest destination
        je no_destination
        cmp dword ptr ds:[0x5B7DA4], 1      ; pending quest type
        je colour_known
        push 0x4EF5CA                       ; pick a colour for the land of the destination
        ret
    no_destination:
        push 0x4EF654                       ; past the colour pick and the amulet check
        ret
    colour_known:
        push 0x4EF62A
        ret
    }
}

static void world_village_fix(BYTE *b)
{
    static const BYTE site[] = { 0x83, 0x3D, 0xA4, 0x7D, 0x5B, 0x00, 0x01, 0x0F, 0x84, 0x60, 0x00, 0x00, 0x00,
                                 0xA1, 0x38, 0x7E, 0x5B, 0x00 },
        loop[] = { 0x6A, 0x05, 0xE8, 0xFD, 0x2E, 0x03, 0x00, 0x83, 0xC4, 0x04, 0x40, 0xA3, 0xA0, 0x7D, 0x5B, 0x00 };
    BYTE *f = b + 0xef5bd; DWORD old;
    if (b != (BYTE *)0x400000 || memcmp(f, site, sizeof site) || memcmp(b + 0xef604, loop, sizeof loop)) return;
    if (!fix_on("village")) { logf("World: village quest fix turned off in the INI"); return; }
    if (!VirtualProtect(f, 13, PAGE_EXECUTE_READWRITE, &old)) return;
    f[0] = 0xE9; *(LONG *)(f + 1) = (LONG)((BYTE *)town_quest_colour - (f + 5));
    memset(f + 5, 0x90, 8);
    VirtualProtect(f, 13, old, &old);
    FlushInstructionCache(GetCurrentProcess(), f, 13);
    logf("World: a village quest with no destination no longer hangs the village screen");
}

/* [ai] think=N: the computer's thinking time in percent of the original (default 100, unchanged).
   Both programs measure it as (now - start) * 100 / 0x151d (magic.exe 0x4a7cf2, shandalar.exe
   0x559e75); a smaller divisor uses the time up sooner. A modern PC searches far more in the same
   time than a 1997 one, so less time still gives the computer more thought than it had then. */
static void ai_think_fix(BYTE *b, DWORD size)
{
    static const BYTE pat[] = { 0x8D, 0x04, 0x80, 0x8D, 0x04, 0x80, 0xB9, 0x1D, 0x15, 0x00, 0x00, 0x99, 0xF7, 0xF9 };
    static const DWORD rvas[] = { 0xa7cec, 0x159e6f };          /* magic.exe, shandalar.exe (1.3) */
    int pct = GetPrivateProfileIntA("ai", "think", 100, g_ini), i; DWORD old, div;
    if (pct == 100 || pct <= 0) return;
    if (pct > 1000) pct = 1000;
    div = (DWORD)(0x151d * pct / 100);
    if (!div) div = 1;
    for (i = 0; i < 2; i++) {
        BYTE *p = b + rvas[i];
        if (rvas[i] + sizeof pat > size || memcmp(p, pat, sizeof pat)) continue;
        if (!VirtualProtect(p + 7, 4, PAGE_EXECUTE_READWRITE, &old)) continue;
        *(DWORD *)(p + 7) = div;
        VirtualProtect(p + 7, 4, old, &old);
        FlushInstructionCache(GetCurrentProcess(), p + 7, 4);
        logf("AI: thinking time set to %d%% of the original ([ai] think=%d)", pct, pct);
    }
}

static void world_fixes(void)
{
    static const BYTE back[] = { 0x0F, 0x84, 0x3F, 0xFF, 0xFF, 0xFF }, zero_last[] = { 0xC7, 0x45, 0xE4, 0, 0, 0, 0 },
        wait[] = { 0xFF, 0x15, 0xF4, 0x79, 0x98, 0x00, 0x2B, 0x45, 0xE4, 0x83, 0xF8, 0x3C };
    BYTE *b = (BYTE *)GetModuleHandleA(NULL); IMAGE_NT_HEADERS32 *nt; DWORD old;
    if (((IMAGE_DOS_HEADER *)b)->e_magic != IMAGE_DOS_SIGNATURE) return;
    nt = (IMAGE_NT_HEADERS32 *)(b + ((IMAGE_DOS_HEADER *)b)->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return;
    ai_think_fix(b, nt->OptionalHeader.SizeOfImage);
    magic_dib_fix(b, nt->OptionalHeader.SizeOfImage);
    if (nt->OptionalHeader.SizeOfImage < 0x15e120) {          /* not World: perhaps FaceMaker */
        if (nt->OptionalHeader.SizeOfImage > 0x7000) facemaker_fixes(b);
        return;
    }
    world_poll_fix(b);
    world_button_fix(b);
    world_key_fix(b);
    world_village_fix(b);
    if (memcmp(b + 0x15e115, back, sizeof back) || memcmp(b + 0x15e05a, zero_last, sizeof zero_last) ||
        memcmp(b + 0x15e08a, wait, sizeof wait)) return;
    if (!VirtualProtect(b + 0x15e117, 1, PAGE_EXECUTE_READWRITE, &old)) return;
    b[0x15e117] = 0x46;                  /* je 0x55e05a -> je 0x55e061 */
    VirtualProtect(b + 0x15e117, 1, old, &old);
    FlushInstructionCache(GetCurrentProcess(), b + 0x15e115, 6);
    g_limiter_ret = b + 0x15e090;
    timeBeginPeriod(1);                  /* so a 1 ms sleep is about 1 ms */
    logf("World map: frame limiter fixed (60 ms a frame), its wait sleeps instead of spinning");
}

/* ---------- hooks: help ---------- */
/* Windows 10/11 have no WinHelp viewer. The game's help file (DUEL.HLP: Help > Help File, and the
   context help in duels, the deck builder and World) is turned into HTML pages the first time it is
   asked for (hlp/), in %LOCALAPPDATA%\mtg95\help\<name>-<size>-<time>\, and the page asked for opens
   in the browser: the topic for HELP_CONTEXT, the contents for anything else.
   The help reader and the browser call use ANSI paths. When the AppData path has a character the ANSI
   code page lacks (a Windows account with a Cyrillic name, on code page 1252: C:\Users\?????\...), the
   pages go in the game's folder instead, in mtg95-help\: the game only runs from a folder whose name
   fits the code page (Setup checks it). The uninstaller removes both. */
static void logline(const char *line);

static void help_root(char *dir, size_t cap)
{
    static int told;
    WCHAR w[MAX_PATH]; BOOL lost = FALSE; DWORD n; int m = 0; char *e;
    n = GetEnvironmentVariableW(L"LOCALAPPDATA", w, MAX_PATH);
    if (n && n < MAX_PATH) {     /* exact codes only: a "best fit" letter would name another folder */
        BOOL utf8 = GetACP() == CP_UTF8;
        m = WideCharToMultiByte(CP_ACP, utf8 ? 0 : WC_NO_BEST_FIT_CHARS, w, -1, dir, (int)cap, NULL, utf8 ? NULL : &lost);
    }
    if (m > 0 && !lost) {
        e = dir + strlen(dir);
        if (e > dir && e[-1] == '\\') *--e = 0;
        lstrcatA(dir, "\\mtg95"); CreateDirectoryA(dir, NULL);
        lstrcatA(dir, "\\help"); CreateDirectoryA(dir, NULL);
        return;
    }
    _snprintf_s(dir, cap, _TRUNCATE, "%smtg95-help", g_dir);
    CreateDirectoryA(dir, NULL);
    if (!told++) logf("help: the pages go in %s: %s", dir, n && n < MAX_PATH ?
        "the AppData folder's path has characters outside the ANSI code page" : "LOCALAPPDATA is not set");
}

static int help_pages(const char *hlp, char *dir, size_t cap)
{
    WIN32_FILE_ATTRIBUTE_DATA fa; char base[MAX_PATH], *b, *e;
    if (!GetFileAttributesExA(hlp, GetFileExInfoStandard, &fa)) return 0;
    b = strrchr(hlp, '\\'); lstrcpynA(base, b ? b + 1 : hlp, MAX_PATH);
    if ((e = strrchr(base, '.')) != NULL) *e = 0;
    help_root(dir, cap);
    _snprintf_s(dir + strlen(dir), cap - strlen(dir), _TRUNCATE, "\\%s-%d-%lx-%lx", base, HLP_HTML_VERSION, fa.nFileSizeLow, fa.ftLastWriteTime.dwLowDateTime);
    CreateDirectoryA(dir, NULL);
    if (GetFileAttributesA(dir) != INVALID_FILE_ATTRIBUTES) return 1;
    logf("help: could not make the folder %s (error %lu)", dir, GetLastError());
    return -1;
}

static int help_topic(const char *file, const char *dir, UINT cmd, ULONG_PTR data, int *made)
{
    char idx[MAX_PATH + 16]; Hlp *h; int topic = -1;
    __try {
        if (!(h = hlp_load(file, logline))) return -2;
        _snprintf_s(idx, sizeof idx, _TRUNCATE, "%s\\index.html", dir);
        if (GetFileAttributesA(idx) == INVALID_FILE_ATTRIBUTES) {
            DWORD t = GetTickCount(); int n = hlp_write_html(h, dir);
            logf("help: %s turned into %d HTML pages in %s (%lu ms)", file, n, dir, GetTickCount() - t);
            *made = 1;
        }
        if (cmd == HELP_CONTEXT || cmd == HELP_CONTEXTPOPUP) topic = hlp_topic_by_id(h, (long)data);
        hlp_free(h);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        logf("help: reading %s failed (exception %08lx)", file, GetExceptionCode());
        return -2;
    }
    return topic;
}

static BOOL WINAPI h_WinHelpA(HWND w, LPCSTR file, UINT cmd, ULONG_PTR data)
{
    char dir[MAX_PATH], page[MAX_PATH + 32]; int topic, made = 0, ok; HINSTANCE r;
    if (cmd == HELP_QUIT) return TRUE;
    ok = file ? help_pages(file, dir, sizeof dir) : 0;
    if (ok <= 0) {
        logf("WinHelp('%s', %u, %lu): %s", file ? file : "", cmd, (unsigned long)data, ok ? "no folder for its pages" : "no such help file");
        return FALSE;
    }
    topic = help_topic(file, dir, cmd, data, &made);
    if (topic == -2) return FALSE;
    if (topic >= 0) _snprintf_s(page, sizeof page, _TRUNCATE, "%s\\t%d.html", dir, topic);
    else _snprintf_s(page, sizeof page, _TRUNCATE, "%s\\index.html", dir);
    r = ShellExecuteA(w, "open", page, NULL, NULL, SW_SHOWNORMAL);
    logf("WinHelp('%s', %u, %lu) -> %s %s", file, cmd, (unsigned long)data, page,
         (INT_PTR)r > 32 ? "opened in the browser" : "could not be opened");
    return (INT_PTR)r > 32;
}

/* ---------- hooks: programs the game starts ---------- */
/* Read Me starts <Windows>\Write.exe, which Windows 11 no longer has: Notepad opens the file instead.
   Help > Tutorial starts the Director 5 tutorial: it gets this DLL too, added to its import table in
   memory before it runs (its file cannot take addimport.py's section: no room for a header, and
   Director finds its own data through the file's last bytes). */
typedef LONG (NTAPI *NtQIP_t)(HANDLE, int, PVOID, ULONG, PULONG);
typedef struct { PVOID r1, peb, r2[2]; ULONG_PTR pid; PVOID r3; } PBI;

static int add_import_to_child(HANDLE proc)
{
    NtQIP_t q = (NtQIP_t)GetProcAddress(GetModuleHandleA("ntdll.dll"), "NtQueryInformationProcess");
    PBI pbi; DWORD base = 0, n = 0, prot, i, k, size, off_ilt, off_iat, off_hn, off_name, addr;
    IMAGE_DOS_HEADER dos; IMAGE_NT_HEADERS32 nt; IMAGE_IMPORT_DESCRIPTOR d, *descs;
    BYTE *blk, *mem = NULL; SIZE_T got; char dll[MAX_PATH]; size_t dl;
    if (!q || q(proc, 0, &pbi, sizeof pbi, NULL) < 0) return 0;
    if (!ReadProcessMemory(proc, (BYTE *)pbi.peb + 8, &base, 4, &got) || !base) return 0;
    if (!ReadProcessMemory(proc, (void *)(ULONG_PTR)base, &dos, sizeof dos, &got) || dos.e_magic != IMAGE_DOS_SIGNATURE ||
        !ReadProcessMemory(proc, (BYTE *)(ULONG_PTR)base + dos.e_lfanew, &nt, sizeof nt, &got) ||
        nt.Signature != IMAGE_NT_SIGNATURE || nt.OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR32_MAGIC)
        return 0;
    for (;; n++) {                                   /* the program's own descriptors */
        if (n > 256 || !ReadProcessMemory(proc, (BYTE *)(ULONG_PTR)base +
                nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress + n * sizeof d, &d, sizeof d, &got))
            return 0;
        if (!d.Name && !d.FirstThunk) break;
    }
    dl = GetModuleFileNameA(g_self, dll, MAX_PATH);
    if (!dl || dl >= MAX_PATH) return 0;
    off_ilt = (n + 2) * sizeof d; off_iat = off_ilt + 8; off_hn = off_iat + 8;
    off_name = off_hn + 16; size = off_name + (DWORD)dl + 1;
    {   /* the new table goes in the unused end of a writable section inside the image (first the
           section holding the program's own import table, then one with file data, then any), or
           else in memory after the image, with SizeOfImage extended over it */
        IMAGE_SECTION_HEADER sh[96];
        WORD ns = nt.FileHeader.NumberOfSections, j;
        BYTE *at = (BYTE *)(ULONG_PTR)base + dos.e_lfanew + 4 + sizeof(IMAGE_FILE_HEADER) + nt.FileHeader.SizeOfOptionalHeader;
        DWORD imp = nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress, pass;
        if (ns > 96 || !ReadProcessMemory(proc, at, sh, ns * sizeof sh[0], &got)) ns = 0;
        for (pass = 0; pass < 3 && !mem; pass++) {
            for (k = 0; k < ns && !mem; k++) {
                DWORD start = sh[k].VirtualAddress + max(sh[k].Misc.VirtualSize, sh[k].SizeOfRawData);
                DWORD end = nt.OptionalHeader.SizeOfImage;
                if (!(sh[k].Characteristics & IMAGE_SCN_MEM_WRITE) || (sh[k].Characteristics & IMAGE_SCN_MEM_EXECUTE)) continue;
                if (pass == 0 && !(imp >= sh[k].VirtualAddress && imp < start)) continue;
                if (pass == 1 && !sh[k].SizeOfRawData) continue;
                for (j = 0; j < ns; j++)
                    if (sh[j].VirtualAddress > sh[k].VirtualAddress && sh[j].VirtualAddress < end) end = sh[j].VirtualAddress;
                start = (start + 15) & ~15u;
                if (end > start && end - start >= size) mem = (BYTE *)(ULONG_PTR)(base + start);
            }
        }
        if (!mem) {
            for (addr = (base + nt.OptionalHeader.SizeOfImage + 0xFFFF) & ~0xFFFFu, i = 0; i < 4096 && !mem; i++, addr += 0x10000)
                mem = (BYTE *)VirtualAllocEx(proc, (void *)(ULONG_PTR)addr, size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
            if (!mem) return 0;
            nt.OptionalHeader.SizeOfImage = ((DWORD)((ULONG_PTR)mem - base) + size + 0xFFF) & ~0xFFFu;
        }
    }
    blk = (BYTE *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size);
    if (!blk) return 0;
    descs = (IMAGE_IMPORT_DESCRIPTOR *)blk;
#define RVA(off) ((DWORD)((ULONG_PTR)mem + (off) - base))
    descs[0].OriginalFirstThunk = RVA(off_ilt);
    descs[0].Name = RVA(off_name);
    descs[0].FirstThunk = RVA(off_iat);
    ReadProcessMemory(proc, (BYTE *)(ULONG_PTR)base + nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress,
                      &descs[1], n * sizeof d, &got);
    *(DWORD *)(blk + off_ilt) = RVA(off_hn);
    *(DWORD *)(blk + off_iat) = RVA(off_hn);
    memcpy(blk + off_hn + 2, "mtg95_init", 11);
    memcpy(blk + off_name, dll, dl + 1);
    nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress = RVA(0);
    nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].Size = (n + 2) * sizeof d;
    nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BOUND_IMPORT].VirtualAddress = 0;
    nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BOUND_IMPORT].Size = 0;
    if (!nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IAT].VirtualAddress) {
        /* no IAT directory: without one the loader looks for the section holding the import table to
           make writable, and finds none for a table in a section's spare room. Give it the range of
           all the address tables. */
        DWORD lo = RVA(off_iat), hi = RVA(off_iat) + 8, v;
        for (k = 1; k <= n; k++) {
            DWORD t = descs[k].FirstThunk, cnt = 0;
            if (!t) continue;
            if (t < lo) lo = t;
            while (cnt < 8192 && ReadProcessMemory(proc, (BYTE *)(ULONG_PTR)base + t + cnt * 4, &v, 4, &got) && v) cnt++;
            if (t + (cnt + 1) * 4 > hi) hi = t + (cnt + 1) * 4;
        }
        nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IAT].VirtualAddress = lo;
        nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IAT].Size = hi - lo;
    }
#undef RVA
    i = WriteProcessMemory(proc, mem, blk, size, &got) &&
        VirtualProtectEx(proc, (BYTE *)(ULONG_PTR)base + dos.e_lfanew, sizeof nt, PAGE_READWRITE, &prot) &&
        WriteProcessMemory(proc, (BYTE *)(ULONG_PTR)base + dos.e_lfanew, &nt, sizeof nt, &got);
    if (i) VirtualProtectEx(proc, (BYTE *)(ULONG_PTR)base + dos.e_lfanew, sizeof nt, prot, &prot);
    HeapFree(GetProcessHeap(), 0, blk);
    return (int)i;
}

/* The games build command lines as "<game folder>\Shandalar.exe /MTGshell" and the like, without
   quotes. When the game folder's path has a space in it, Windows still finds the program, but the
   program's own argv[0] is cut at the space: FaceMaker then changes to the wrong folder and stops
   with "fonts.cv could not be opened". quote_program puts quotes round the program's path when it
   is unquoted, has a space in it, and the part before the first space is not a program itself.
   Returns cmd unchanged, or out. */
static int is_file(const char *p)
{
    DWORD a = GetFileAttributesA(p);
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

static int is_program(const char *p, size_t n)
{
    char f[MAX_PATH + 8];
    if (n == 0 || n >= MAX_PATH) return 0;
    memcpy(f, p, n); f[n] = 0;
    if (is_file(f)) return 1;
    lstrcatA(f, ".exe");
    return is_file(f);
}

static const char *quote_program(const char *cmd, char *out, size_t outsz)
{
    const char *c = cmd, *sp;
    if (!c) return cmd;
    while (*c == ' ' || *c == '\t') c++;
    if (*c == '"' || !(sp = strchr(c, ' ')) || is_program(c, (size_t)(sp - c))) return cmd;
    for (sp = strchr(sp + 1, ' '); ; sp = strchr(sp + 1, ' ')) {
        size_t n = sp ? (size_t)(sp - c) : strlen(c);
        if (is_program(c, n)) {
            if (n + strlen(c + n) + 3 > outsz) return cmd;
            out[0] = '"'; memcpy(out + 1, c, n); out[n + 1] = '"';
            lstrcpyA(out + n + 2, c + n);
            return out;
        }
        if (!sp) return cmd;
    }
}

static UINT WINAPI h_WinExec(LPCSTR cmd, UINT show)
{
    char q[1024]; const char *c = quote_program(cmd, q, sizeof q); UINT r = WinExec(c, show);
    logf("WinExec '%s'%s -> %u", c, c != cmd ? " (quotes added)" : "", r);
    return r;
}

/* Shandalar starts FaceMaker with _spawnl(_P_WAIT, path, path, "/S", NULL); the C library joins
   the arguments with spaces and no quotes. Quote the ones with spaces, then spawn as before with
   the C library the game uses. */
typedef intptr_t (__cdecl *SpawnV)(int, const char *, const char *const *);
static intptr_t __cdecl h__spawnl(int mode, const char *path, const char *arg0, ...)
{
    const char *argv[33]; char buf[32][MAX_PATH + 2]; int n = 0, quoted = 0; va_list ap; const char *a = arg0;
    SpawnV spawnv = (SpawnV)GetProcAddress(GetModuleHandleA("msvcrt.dll"), "_spawnv");
    intptr_t r;
    va_start(ap, arg0);
    while (a && n < 32) {
        size_t len = strlen(a);
        if (a[0] != '"' && strpbrk(a, " \t") && len < MAX_PATH) {
            buf[n][0] = '"'; memcpy(buf[n] + 1, a, len); buf[n][len + 1] = '"'; buf[n][len + 2] = 0;
            argv[n] = buf[n]; quoted = 1;
        } else argv[n] = a;
        n++;
        a = va_arg(ap, const char *);
    }
    va_end(ap);
    argv[n] = NULL;
    if (!spawnv) { errno = ENOENT; return -1; }
    r = spawnv(mode, path, argv);
    logf("_spawnl '%s'%s -> %d", path, quoted ? " (quotes added to its arguments)" : "", (int)r);
    return r;
}

static BOOL WINAPI h_CreateProcessA(LPCSTR app, LPSTR cmd, LPSECURITY_ATTRIBUTES pa, LPSECURITY_ATTRIBUTES ta, BOOL inh,
                                    DWORD fl, LPVOID env, LPCSTR dir, LPSTARTUPINFOA si, LPPROCESS_INFORMATION pi)
{
    char prog[MAX_PATH] = "", *b, qcmd[1024]; const char *rest = "", *c; size_t n = 0; BOOL r;
    if (!app && cmd) { const char *q = quote_program(cmd, qcmd, sizeof qcmd); if (q != cmd) { logf("CreateProcessA: quotes added to '%s'", cmd); cmd = qcmd; } }
    c = cmd;
    if (app) {
        lstrcpynA(prog, app, MAX_PATH);
        if (c) { while (*c == ' ') c++; if (*c == '"') { c = strchr(c + 1, '"'); c = c ? c + 1 : ""; } else while (*c && *c != ' ') c++; rest = c; }
    } else if (c) {
        while (*c == ' ') c++;
        if (*c == '"') { c++; while (c[n] && c[n] != '"') n++; rest = c[n] ? c + n + 1 : c + n; }
        else { while (c[n] && c[n] != ' ') n++; rest = c + n; }
        if (n >= MAX_PATH) n = MAX_PATH - 1;
        memcpy(prog, c, n); prog[n] = 0;
    }
    b = strrchr(prog, '\\'); b = b ? b + 1 : prog;
    if (!_stricmp(b, "write.exe") && GetFileAttributesA(prog) == INVALID_FILE_ATTRIBUTES) {
        char file[MAX_PATH], nc[2 * MAX_PATH + 32], win[MAX_PATH];
        while (*rest == ' ') rest++;
        lstrcpynA(file, rest, MAX_PATH);
        n = strlen(file);
        while (n && (file[n - 1] == ' ' || file[n - 1] == '"')) file[--n] = 0;
        if (file[0] == '"') memmove(file, file + 1, n--);
        GetWindowsDirectoryA(win, MAX_PATH);
        _snprintf_s(nc, sizeof nc, _TRUNCATE, "\"%s\\notepad.exe\" \"%s\"", win, file);
        r = CreateProcessA(NULL, nc, pa, ta, inh, fl, env, dir, si, pi);
        logf("%s is not part of Windows any more: opened '%s' with Notepad (%s)", prog, file, r ? "ok" : "failed");
        return r;
    }
    if (!_stricmp(b, "tutorial.exe")) {
        r = CreateProcessA(app, cmd, pa, ta, inh, fl | CREATE_SUSPENDED, env, dir, si, pi);
        if (r) {
            int ok = add_import_to_child(pi->hProcess);
            logf("started %s with mtg95.dll %s", prog, ok ? "added" : "NOT added (it runs without the fixes)");
            if (!(fl & CREATE_SUSPENDED)) ResumeThread(pi->hThread);
        } else logf("could not start %s (error %lu)", prog, GetLastError());
        return r;
    }
    r = CreateProcessA(app, cmd, pa, ta, inh, fl, env, dir, si, pi);
    logf("CreateProcessA '%s' '%s' -> %s", app ? app : "", cmd ? cmd : "", r ? "started" : "failed");
    return r;
}

/* ---------- hooks: module loading ---------- */
static void patch_all(const char *why);

static HMODULE WINAPI h_LoadLibraryA(LPCSTR n)
{
    HMODULE r = LoadLibraryA(n);
    if (g_trace_loads) logf("LoadLibraryA(%s) -> %p (error %lu)", n ? n : "", (void *)r, r ? 0 : GetLastError());
    if (r) patch_all(n);
    return r;
}

static HMODULE WINAPI h_LoadLibraryExA(LPCSTR n, HANDLE f, DWORD fl)
{
    HMODULE r = LoadLibraryExA(n, f, fl);
    if (r && !(fl & (LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_DATAFILE_EXCLUSIVE | LOAD_LIBRARY_AS_IMAGE_RESOURCE)))
        patch_all(n);
    return r;
}

static FARPROC WINAPI h_GetProcAddress(HMODULE m, LPCSTR n);

/* ---------- ManaLink: "Local Area Network" over TCP/IP ----------
 * ManaLink's four connection types are DirectPlay service providers (its list is filled at
 * Manalink.exe 0x415dc3): GatheringNet = TCP/IP through TEN's client (TEN is long gone), Local Area
 * Network = IPX, Modem, Serial. Windows has had no IPX since Vista, so DirectPlayCreate(IPX) fails
 * (c:\debug.txt: "Could not create a DirectPlay object") and ManaLink cannot reach another PC at all.
 * The LAN routine (0x409a87) only enumerates sessions, then joins the one it finds or creates one,
 * so the TCP/IP provider serves it unchanged: DirectPlay asks for the other computer's address (left
 * blank, it searches the local network). Manalink.exe imports only this function from DirectPlay. */
static int g_is_manalink;
static const GUID g_sp_ipx   = { 0x685bc400, 0x9d2c, 0x11cf, { 0xa9, 0xcd, 0x00, 0xaa, 0x00, 0x68, 0x86, 0xe3 } };
static const GUID g_sp_tcpip = { 0x36e95ee0, 0x8577, 0x11cf, { 0x96, 0x0c, 0x00, 0x80, 0xc7, 0x53, 0x4e, 0x82 } };
typedef HRESULT (WINAPI *dpcreate_t)(GUID *sp, void **dp, void *outer);
static HRESULT WINAPI h_DirectPlayCreate(GUID *sp, void **dp, void *outer)
{
    static dpcreate_t real; HRESULT r; char w[MAX_PATH + 16]; int swapped = 0;
    if (!real) real = (dpcreate_t)GetProcAddress(GetModuleHandleA("dplayx.dll"), "DirectPlayCreate");
    if (!real) return E_FAIL;
    if (sp && !memcmp(sp, &g_sp_ipx, sizeof *sp) && fix_on("lan")) { sp = (GUID *)&g_sp_tcpip; swapped = 1; }
    r = real(sp, dp, outer);
    logf("DirectPlayCreate from %s%s -> %08lx", who(_ReturnAddress(), w),
         swapped ? " for IPX: TCP/IP used instead (Windows has no IPX)" : "", (unsigned long)r);
    return r;
}

/* ---------- import table patching ---------- */
typedef struct { const char *dll, *name; void *hook, *real; } Hook;
#define H(dll, fn) { dll, #fn, (void *)h_##fn, NULL }
static Hook g_hooks[] = {
    H("user32.dll", GetSystemMetrics),   H("gdi32.dll", GetDeviceCaps),     H("user32.dll", ChangeDisplaySettingsA),
    H("user32.dll", GetCursorPos),       H("user32.dll", SetCursorPos),     H("user32.dll", WindowFromPoint),
    H("user32.dll", ClientToScreen),     H("user32.dll", ScreenToClient),   H("user32.dll", GetWindowRect),
    H("user32.dll", GetClientRect),      H("user32.dll", MapWindowPoints),  H("user32.dll", TrackPopupMenu),
    H("user32.dll", MoveWindow),         H("user32.dll", SetWindowPos),     H("user32.dll", CreateWindowExA),
    H("user32.dll", SetWindowLongA),     H("user32.dll", ShowWindow),       H("user32.dll", GetDC),
    H("user32.dll", GetWindowDC),        H("user32.dll", DialogBoxParamA),  H("user32.dll", CreateDialogParamA),
    H("user32.dll", DialogBoxIndirectParamA), H("user32.dll", CreateDialogIndirectParamA),
    H("user32.dll", MessageBoxA),        H("kernel32.dll", LoadLibraryA),   H("kernel32.dll", LoadLibraryExA),
    H("kernel32.dll", GetProcAddress),  H("winmm.dll", mciSendCommandA),  H("kernel32.dll", CreateProcessA),
    H("user32.dll", SystemParametersInfoA), H("gdi32.dll", CreateICA),  H("comdlg32.dll", PrintDlgA),
    H("kernel32.dll", ReadFile),        H("kernel32.dll", _lread),         H("ddraw.dll", DirectDrawCreate),
    H("user32.dll", WinHelpA),
    H("advapi32.dll", RegOpenKeyExA),   H("advapi32.dll", RegOpenKeyA),    H("advapi32.dll", RegCloseKey),
    H("advapi32.dll", RegQueryValueExA), H("kernel32.dll", CreateFileMappingA), H("gdi32.dll", CreateDIBSection), H("msvcrt.dll", clock),
    H("kernel32.dll", GetDriveTypeA),   H("kernel32.dll", WinExec),        H("msvcrt.dll", _spawnl),
    H("user32.dll", PeekMessageA),      H("dplayx.dll", DirectPlayCreate), H("avifil32.dll", AVIStreamRead),
    H("user32.dll", GetAsyncKeyState),
};
#define NHOOKS (sizeof g_hooks / sizeof g_hooks[0])

static FARPROC WINAPI h_GetProcAddress(HMODULE m, LPCSTR n)
{
    FARPROC r = GetProcAddress(m, n); size_t k; char w[MAX_PATH + 16];
    if (g_trace_loads) {
        char mn[MAX_PATH] = "";
        GetModuleFileNameA(m, mn, MAX_PATH);
        if (IS_INTRESOURCE(n)) logf("GetProcAddress(%s, #%u) from %s -> %p", mn, (unsigned)(ULONG_PTR)n, who(_ReturnAddress(), w), (void *)r);
        else logf("GetProcAddress(%s, %s) from %s -> %p", mn, n, who(_ReturnAddress(), w), (void *)r);
    }
    if (r) for (k = 0; k < NHOOKS; k++)
        if ((void *)r == g_hooks[k].real) {
            if (first_time(_ReturnAddress(), 7)) logf("GetProcAddress(%s) from %s -> hook", g_hooks[k].name, who(_ReturnAddress(), w));
            return (FARPROC)g_hooks[k].hook;
        }
    return r;
}

static int patch_module(HMODULE m)
{
    BYTE *b = (BYTE *)m; IMAGE_DOS_HEADER *dos = (IMAGE_DOS_HEADER *)b; IMAGE_NT_HEADERS32 *nt;
    IMAGE_DATA_DIRECTORY *dd; IMAGE_IMPORT_DESCRIPTOR *d; int n = 0;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return 0;
    nt = (IMAGE_NT_HEADERS32 *)(b + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return 0;
    dd = &nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dd->VirtualAddress || !dd->Size) return 0;
    for (d = (IMAGE_IMPORT_DESCRIPTOR *)(b + dd->VirtualAddress); d->Name; d++) {
        const char *dll = (const char *)(b + d->Name);
        IMAGE_THUNK_DATA32 *iat = (IMAGE_THUNK_DATA32 *)(b + d->FirstThunk);
        IMAGE_THUNK_DATA32 *ilt = d->OriginalFirstThunk ? (IMAGE_THUNK_DATA32 *)(b + d->OriginalFirstThunk) : NULL;
        int i;
        for (i = 0; iat[i].u1.Function; i++) {
            void *cur = (void *)(ULONG_PTR)iat[i].u1.Function; const char *nm = NULL; size_t k;
            if (ilt && !(ilt[i].u1.Ordinal & IMAGE_ORDINAL_FLAG32))
                nm = (const char *)((IMAGE_IMPORT_BY_NAME *)(b + ilt[i].u1.AddressOfData))->Name;
            for (k = 0; k < NHOOKS; k++) {
                Hook *h = &g_hooks[k];
                /* ManaLink gets only its network fix: it places itself on the real screen */
                if (g_is_manalink && h->hook != (void *)h_DirectPlayCreate) continue;
                if (h->hook == (void *)h_GetAsyncKeyState && !g_is_tutorial) continue;   /* the Tutorial's only */
                if (cur == h->hook) break;
                if ((h->real && cur == h->real) || (nm && !strcmp(nm, h->name) && !_stricmp(dll, h->dll))) {
                    DWORD old;
                    if (VirtualProtect(&iat[i], sizeof iat[i], PAGE_READWRITE, &old)) {
                        iat[i].u1.Function = (DWORD)(ULONG_PTR)h->hook;
                        VirtualProtect(&iat[i], sizeof iat[i], old, &old);
                        n++;
                    }
                    break;
                }
            }
        }
    }
    return n;
}


static int is_game_module(HMODULE m, char *path)
{
    DWORD n;
    if (m == g_self) return 0;
    n = GetModuleFileNameA(m, path, MAX_PATH);
    if (!n || n >= MAX_PATH) return 0;
    if (!_strnicmp(path, g_dir, g_dirlen) && !strchr(path + g_dirlen, '\\')) return 1;
    return g_exedirlen && !_strnicmp(path, g_exedir, g_exedirlen) && !strchr(path + g_exedirlen, '\\');
}

static void patch_all(const char *why)
{
    HMODULE mods[512]; DWORD need, i, cnt; char path[MAX_PATH];
    size_t k;
    EnterCriticalSection(&g_cs);
    for (k = 0; k < NHOOKS; k++)
        if (!g_hooks[k].real && GetModuleHandleA(g_hooks[k].dll))
            g_hooks[k].real = (void *)GetProcAddress(GetModuleHandleA(g_hooks[k].dll), g_hooks[k].name);
    if (K32EnumProcessModules(GetCurrentProcess(), mods, sizeof mods, &need)) {
        cnt = need / sizeof(HMODULE);
        if (cnt > 512) cnt = 512;
        for (i = 0; i < cnt; i++)
            if (is_game_module(mods[i], path)) {
                int n = patch_module(mods[i]);
                /* The file name: the module is directly in the helper's folder or, for the Tutorial on the
                   disc, in the EXE's, whose path can be shorter than the helper's (path + g_dirlen then
                   pointed past the end of the name). */
                if (n) logf("hooked %d imports in %s (%s)", n, strrchr(path, '\\') + 1, why);
            }
    }
    LeaveCriticalSection(&g_cs);
}

/* ---------- entry ---------- */
static void logline(const char *line) { logf("%s", line); }

__declspec(dllexport) void mtg95_init(void) { }

BOOL WINAPI DllMain(HINSTANCE h, DWORD why, LPVOID res)
{
    (void)res;
    if (why == DLL_PROCESS_ATTACH) {
        char *s, exe[MAX_PATH]; size_t k;
        g_self = h;
        InitializeCriticalSection(&g_cs);
        g_tls = TlsAlloc();
        GetModuleFileNameA(h, g_dir, MAX_PATH);
        s = strrchr(g_dir, '\\');
        if (s) s[1] = 0;
        g_dirlen = strlen(g_dir);
        sprintf(g_ini, "%smtg95.ini", g_dir);
        sprintf(g_log, "%smtg95.log", g_dir);
        g_logging = GetPrivateProfileIntA("debug", "log", 1, g_ini);
        g_trace_loads = GetPrivateProfileIntA("debug", "getproc", 0, g_ini);
        {   /* keep the log small: past 1 MB it becomes mtg95.old.log and a new one starts */
            WIN32_FILE_ATTRIBUTE_DATA fa; char old[MAX_PATH];
            if (GetFileAttributesExA(g_log, GetFileExInfoStandard, &fa) && (fa.nFileSizeHigh || fa.nFileSizeLow > (1u << 20))) {
                sprintf(old, "%smtg95.old.log", g_dir);
                MoveFileExA(g_log, old, MOVEFILE_REPLACE_EXISTING);
            }
        }
        for (k = 0; k < NHOOKS; k++)
            g_hooks[k].real = (void *)GetProcAddress(GetModuleHandleA(g_hooks[k].dll), g_hooks[k].name);
        GetModuleFileNameA(NULL, exe, MAX_PATH);
        strcpy(g_exedir, exe);
        s = strrchr(g_exedir, '\\');
        if (s) { s[1] = 0; g_exedirlen = strlen(g_exedir); }
        if (g_exedirlen == g_dirlen && !_strnicmp(g_exedir, g_dir, g_dirlen)) g_exedirlen = 0;
        s = strrchr(exe, '\\');
        g_is_tutorial = !_stricmp(s ? s + 1 : exe, "tutorial.exe");
        g_is_manalink = !_stricmp(s ? s + 1 : exe, "manalink.exe");
        logf("mtg95 %s loaded into %s, command line: %s (code page %u)", MTG95_VERSION, exe, GetCommandLineA(), GetACP());
        cp_fix_init();
        patch_all("startup");
        if (g_is_manalink) return TRUE;
        world_fixes();
        GdiSetBatchLimit(1);
        if (GetPrivateProfileIntA("video", "indeo", 1, g_ini))
            logf("Indeo 4 video decoder installed for this process (%d of 2 FOURCC spellings)", iv41_install(logline));
    } else if (why == DLL_THREAD_ATTACH) {
        GdiSetBatchLimit(1);
    } else if (why == DLL_THREAD_DETACH && g_tls != TLS_OUT_OF_INDEXES) {
        TState *t = (TState *)TlsGetValue(g_tls);
        if (t && t != &g_dummy) { TlsSetValue(g_tls, NULL); HeapFree(GetProcessHeap(), 0, t); }
    }
    return TRUE;
}
