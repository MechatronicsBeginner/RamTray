/* RamTray - RAM usage as a number in the Windows 11 tray.
 *
 * How it stays small: one hidden window, one timer, no framework. Once a second
 * it asks Windows for the memory counters (one cheap call) and compares the
 * result with what is already on screen. It redraws the icon only if the number,
 * colour or icon size changed; otherwise it goes straight back to sleep.
 */
#ifndef UNICODE
#define UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <stdio.h>
#include <wchar.h>

/* ---------------------------------------------------------------- settings */
#define UPDATE_MS    1000     /* how often to read RAM usage */
#define WARN_PCT     80       /* orange from here */
#define CRIT_PCT     90       /* red from here */
#define FONT_NAME    L"Segoe UI Semibold"

#define APP          L"RamTray"
#define APP_KEY      L"Software\\RamTray"
#define RUN_KEY      L"Software\\Microsoft\\Windows\\CurrentVersion\\Run"
#define APPROVED_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run"
#define THEME_KEY    L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize"
#define NOTIFY_KEY   L"Control Panel\\NotifyIconSettings"

#define WM_TRAY      (WM_APP + 1)
#define TIMER_ID     1
enum { CMD_TASKMGR = 1, CMD_AUTOSTART, CMD_EXIT };

static HWND  g_wnd;
static UINT  g_taskbar_created;
static WCHAR g_exe[MAX_PATH];

/* What is on screen now. A redraw happens only when one of these changes. */
static HICON g_icon;
static int   g_pct = -1, g_size;
static BOOL  g_light, g_added;
static WCHAR g_tip[128];

/* ----------------------------------------------------------------- reading */
/* In use = total - available, the same definition Task Manager uses. Cached
 * files Windows can drop at any moment count as available, not as in use. */
static int percent(ULONGLONG used, ULONGLONG total)
{
    return total ? (int)((used * 100 + total / 2) / total) : 0;
}

static BOOL read_ram(ULONGLONG *used, ULONGLONG *total)
{
    MEMORYSTATUSEX m = { .dwLength = sizeof m };
    if (!GlobalMemoryStatusEx(&m)) return FALSE;
    *total = m.ullTotalPhys;
    *used  = m.ullTotalPhys - m.ullAvailPhys;
    return TRUE;
}

/* ----------------------------------------------------------------- drawing */
static COLORREF pick_color(int pct, BOOL light)
{
    if (pct >= CRIT_PCT) return light ? RGB(196, 30, 30)  : RGB(255, 99, 92);
    if (pct >= WARN_PCT) return light ? RGB(176, 84, 0)   : RGB(255, 170, 60);
    return light ? RGB(0, 0, 0) : RGB(255, 255, 255);
}

typedef struct { int ink, left, advance, height, top; } Digits;

/* Measure the actual ink of 0-9, so two digits can fill the icon edge to edge. */
static BOOL measure(HDC dc, Digits *d)
{
    ABC abc[10];
    GLYPHMETRICS gm;
    TEXTMETRICW tm;
    const MAT2 id = { {0, 1}, {0, 0}, {0, 0}, {0, 1} };
    if (!GetCharABCWidthsW(dc, L'0', L'9', abc) || !GetTextMetricsW(dc, &tm)) return FALSE;
    if (GetGlyphOutlineW(dc, L'0', GGO_METRICS, &gm, 0, NULL, &id) == GDI_ERROR) return FALSE;
    int left = 99, right = 99;
    d->advance = 0;
    for (int i = 0; i < 10; i++) {
        int adv = abc[i].abcA + (int)abc[i].abcB + abc[i].abcC;
        if (adv > d->advance) d->advance = adv;
        if (abc[i].abcA < left)  left  = abc[i].abcA;
        if (abc[i].abcC < right) right = abc[i].abcC;
    }
    d->left   = left;
    d->ink    = 2 * d->advance - left - right;
    d->height = (int)gm.gmBlackBoxY;
    d->top    = tm.tmAscent - gm.gmptGlyphOrigin.y;
    return TRUE;
}

static HFONT make_font(int px)
{
    return CreateFontW(-px, 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, OUT_TT_PRECIS,
                       CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, FONT_NAME);
}

/* Draw the number as white-on-black, then use that brightness as the alpha
 * channel: smooth edges on any taskbar colour. Caller destroys the icon. */
static HICON make_icon(int pct, int size, COLORREF color)
{
    static int fit_size, fit_px;              /* best font size, cached per icon size */
    WCHAR text[4];
    if (pct > 99) pct = 99;                   /* three digits are unreadable at 16 px */
    if (pct < 0)  pct = 0;
    int len = swprintf(text, 4, L"%d", pct);

    BITMAPINFO bi = { .bmiHeader = { .biSize = sizeof(BITMAPINFOHEADER), .biWidth = size,
                      .biHeight = -size, .biPlanes = 1, .biBitCount = 32, .biCompression = BI_RGB } };
    DWORD *px = NULL;
    HDC dc = CreateCompatibleDC(NULL);
    HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, (void **)&px, NULL, 0);
    HBITMAP mask = CreateBitmap(size, size, 1, 1, NULL);
    HICON icon = NULL;
    if (dc && bmp && mask) {
        HGDIOBJ old_bmp = SelectObject(dc, bmp);
        Digits d = {0};
        if (fit_size != size) {
            int p = size * 2;
            for (; p > 6; p--) {
                HFONT f = make_font(p);
                HGDIOBJ o = SelectObject(dc, f);
                BOOL ok = measure(dc, &d) && d.ink <= size && d.height <= size;
                SelectObject(dc, o);
                DeleteObject(f);
                if (ok) break;
            }
            fit_px = p;
            fit_size = size;
        }
        HFONT font = make_font(fit_px);
        HGDIOBJ old_font = SelectObject(dc, font);
        measure(dc, &d);
        PatBlt(dc, 0, 0, size, size, BLACKNESS);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(255, 255, 255));
        int x = (size - d.ink) / 2 - d.left;
        if (len == 1) x += d.advance / 2;
        TextOutW(dc, x, (size - d.height) / 2 - d.top, text, len);
        GdiFlush();
        DWORD rgb = ((DWORD)GetRValue(color) << 16) | ((DWORD)GetGValue(color) << 8) | GetBValue(color);
        for (int i = 0; i < size * size; i++)
            px[i] = ((px[i] & 0xFF) << 24) | rgb;
        SelectObject(dc, old_font);
        DeleteObject(font);
        SelectObject(dc, old_bmp);

        HDC mdc = CreateCompatibleDC(NULL);   /* mask is ignored for alpha icons, but must be valid */
        HGDIOBJ old_mask = SelectObject(mdc, mask);
        PatBlt(mdc, 0, 0, size, size, BLACKNESS);
        SelectObject(mdc, old_mask);
        DeleteDC(mdc);
        ICONINFO ii = { TRUE, 0, 0, mask, bmp };
        icon = CreateIconIndirect(&ii);
    }
    if (mask) DeleteObject(mask);
    if (bmp)  DeleteObject(bmp);
    if (dc)   DeleteDC(dc);
    return icon;
}

static BOOL taskbar_is_light(void)
{
    DWORD v = 0, cb = sizeof v;
    RegGetValueW(HKEY_CURRENT_USER, THEME_KEY, L"SystemUsesLightTheme", RRF_RT_REG_DWORD, NULL, &v, &cb);
    return v != 0;
}

static int tray_icon_size(void)
{
    HWND bar = FindWindowW(L"Shell_TrayWnd", NULL);
    UINT dpi = bar ? GetDpiForWindow(bar) : 0;
    int s = GetSystemMetricsForDpi(SM_CXSMICON, dpi ? dpi : GetDpiForSystem());
    return s >= 16 ? s : 16;
}

/* -------------------------------------------------------------------- tray */
static BOOL notify(DWORD action)
{
    NOTIFYICONDATAW n = { .cbSize = sizeof n };
    n.hWnd = g_wnd;
    n.uID = 1;
    n.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
    n.uCallbackMessage = WM_TRAY;
    n.hIcon = g_icon;
    lstrcpynW(n.szTip, g_tip, ARRAYSIZE(n.szTip));
    if (!Shell_NotifyIconW(action, &n)) return FALSE;
    if (action == NIM_ADD) {
        n.uVersion = NOTIFYICON_VERSION_4;
        Shell_NotifyIconW(NIM_SETVERSION, &n);
    }
    return TRUE;
}

static void refresh(void)
{
    ULONGLONG used, total;
    if (!read_ram(&used, &total)) return;
    int pct = percent(used, total), size = tray_icon_size();
    BOOL light = taskbar_is_light(), changed = FALSE;

    WCHAR tip[128];
    const double GB = 1073741824.0;
    swprintf(tip, ARRAYSIZE(tip), L"RAM %d%%\n%.1f of %.1f GB in use", pct, used / GB, total / GB);
    if (wcscmp(tip, g_tip)) { wcscpy(g_tip, tip); changed = TRUE; }

    HICON old = NULL;
    if (pct != g_pct || size != g_size || light != g_light || !g_icon) {
        HICON fresh = make_icon(pct, size, pick_color(pct, light));
        if (fresh) {
            old = g_icon;
            g_icon = fresh;
            g_pct = pct; g_size = size; g_light = light;
            changed = TRUE;
        }
    }
    if (!g_added) {
        /* At logon the taskbar may not be ready: keep trying every tick. NIM_ADD can
         * also time out after it worked, in which case MODIFY succeeds. */
        g_added = notify(NIM_ADD) || notify(NIM_MODIFY);
    } else if (changed) {
        g_added = notify(NIM_MODIFY);
    }
    if (old) DestroyIcon(old);
}

/* ----------------------------------------------------------------- pinning */
/* Same approach as CustomFanController: Windows 11 keeps one key per tray icon
 * (matched by full exe path); IsPromoted=1 means "always show on the taskbar".
 * The key appears only after the icon was shown once, so this is retried. Done
 * once per exe location: unpin it in Settings and it stays unpinned. */
static BOOL same_exe(const WCHAR *entry, const WCHAR *exe)
{
    if (!_wcsicmp(entry, exe)) return TRUE;
    const WCHAR *rest = entry[0] == L'{' ? wcsstr(entry, L"}\\") : NULL;   /* {known-folder}\... */
    if (!rest || !rest[2]) return FALSE;
    rest++;                                                                 /* keep the backslash */
    size_t a = wcslen(exe), b = wcslen(rest);
    return a > b && !_wcsicmp(exe + a - b, rest);
}

static BOOL already_pinned_once(void)
{
    WCHAR p[MAX_PATH] = L"";
    DWORD cb = sizeof p;
    return !RegGetValueW(HKEY_CURRENT_USER, APP_KEY, L"PinnedFor", RRF_RT_REG_SZ, NULL, p, &cb)
        && !_wcsicmp(p, g_exe);
}

static BOOL try_pin(void)
{
    HKEY root;
    BOOL found = FALSE;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, NOTIFY_KEY, 0, KEY_READ, &root)) return FALSE;
    WCHAR sub[256];
    for (DWORD i = 0; ; i++) {
        DWORD n = ARRAYSIZE(sub);
        if (RegEnumKeyExW(root, i, sub, &n, NULL, NULL, NULL, NULL)) break;
        WCHAR path[1024];
        DWORD cb = sizeof path, one = 1;
        if (RegGetValueW(root, sub, L"ExecutablePath", RRF_RT_REG_SZ, NULL, path, &cb)) continue;
        if (same_exe(path, g_exe) &&
            !RegSetKeyValueW(root, sub, L"IsPromoted", REG_DWORD, &one, sizeof one))
            found = TRUE;
    }
    RegCloseKey(root);
    if (found)
        RegSetKeyValueW(HKEY_CURRENT_USER, APP_KEY, L"PinnedFor", REG_SZ, g_exe,
                        (DWORD)((wcslen(g_exe) + 1) * sizeof(WCHAR)));
    return found;
}

static void pin_step(void)      /* called every tick; acts at about 2, 6, 15 and 45 s */
{
    static int seconds;
    static BOOL done;
    if (done || !g_added) return;
    seconds++;
    if (seconds == 1 && already_pinned_once()) { done = TRUE; return; }
    if (seconds == 2 || seconds == 6 || seconds == 15 || seconds == 45)
        done = try_pin() || seconds == 45;
}

/* ------------------------------------------------------- start with Windows */
static void run_command(WCHAR *out, size_t n) { swprintf(out, n, L"\"%ls\"", g_exe); }

static BOOL autostart_on(void)
{
    WCHAR want[MAX_PATH + 3], have[MAX_PATH + 3];
    DWORD cb = sizeof have;
    run_command(want, ARRAYSIZE(want));
    if (RegGetValueW(HKEY_CURRENT_USER, RUN_KEY, APP, RRF_RT_REG_SZ, NULL, have, &cb)) return FALSE;
    if (_wcsicmp(want, have)) return FALSE;
    BYTE state[12] = {0};                     /* odd first byte = switched off in Task Manager */
    cb = sizeof state;
    RegGetValueW(HKEY_CURRENT_USER, APPROVED_KEY, APP, RRF_RT_REG_BINARY, NULL, state, &cb);
    return !(state[0] & 1);
}

static void toggle_autostart(void)
{
    if (autostart_on()) {
        RegDeleteKeyValueW(HKEY_CURRENT_USER, RUN_KEY, APP);
    } else {
        WCHAR cmd[MAX_PATH + 3];
        run_command(cmd, ARRAYSIZE(cmd));
        RegSetKeyValueW(HKEY_CURRENT_USER, RUN_KEY, APP, REG_SZ, cmd,
                        (DWORD)((wcslen(cmd) + 1) * sizeof(WCHAR)));
        RegDeleteKeyValueW(HKEY_CURRENT_USER, APPROVED_KEY, APP);
    }
}

/* -------------------------------------------------------------------- menu */
static void open_task_manager(void)
{
    ShellExecuteW(NULL, L"open", L"taskmgr.exe", NULL, NULL, SW_SHOWNORMAL);
}

static void show_menu(int x, int y)
{
    HMENU m = CreatePopupMenu();
    const WCHAR *line2 = wcschr(g_tip, L'\n');
    AppendMenuW(m, MF_STRING | MF_GRAYED, 0, line2 ? line2 + 1 : g_tip);
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING, CMD_TASKMGR, L"Open Task Manager");
    AppendMenuW(m, MF_STRING | (autostart_on() ? MF_CHECKED : 0), CMD_AUTOSTART, L"Start with Windows");
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING, CMD_EXIT, L"Exit");
    SetForegroundWindow(g_wnd);               /* or the menu won't close on an outside click */
    int cmd = TrackPopupMenuEx(m, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, x, y, g_wnd, NULL);
    PostMessageW(g_wnd, WM_NULL, 0, 0);
    DestroyMenu(m);
    if (cmd == CMD_TASKMGR)   open_task_manager();
    if (cmd == CMD_AUTOSTART) toggle_autostart();
    if (cmd == CMD_EXIT)      DestroyWindow(g_wnd);
}

static LRESULT CALLBACK wndproc(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
    if (g_taskbar_created && msg == g_taskbar_created) {   /* Explorer restarted: icon is gone */
        g_added = FALSE;
        refresh();
        return 0;
    }
    switch (msg) {
    case WM_TIMER:
        refresh();
        pin_step();
        return 0;
    case WM_TRAY:
        if (LOWORD(lp) == NIN_SELECT || LOWORD(lp) == NIN_KEYSELECT) open_task_manager();
        if (LOWORD(lp) == WM_CONTEXTMENU) show_menu((short)LOWORD(wp), (short)HIWORD(wp));
        return 0;
    case WM_DESTROY:
        notify(NIM_DELETE);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(w, msg, wp, lp);
}

#ifndef RAMTRAY_TEST
int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, PWSTR args, int show)
{
    (void)prev; (void)args; (void)show;
    CreateMutexW(NULL, FALSE, L"Local\\RamTray.SingleInstance");
    if (GetLastError() == ERROR_ALREADY_EXISTS) return 0;
    GetModuleFileNameW(NULL, g_exe, ARRAYSIZE(g_exe));
    g_taskbar_created = RegisterWindowMessageW(L"TaskbarCreated");

    /* A normal hidden window, not a message-only one: those miss TaskbarCreated. */
    WNDCLASSW wc = { .lpfnWndProc = wndproc, .hInstance = inst, .lpszClassName = APP };
    RegisterClassW(&wc);
    g_wnd = CreateWindowExW(WS_EX_TOOLWINDOW, APP, APP, WS_POPUP, 0, 0, 0, 0, NULL, NULL, inst, NULL);
    if (!g_wnd) return 1;
    refresh();
    /* Coalescable: Windows may shift each tick up to 250 ms to batch it with other wake-ups. */
    SetCoalescableTimer(g_wnd, TIMER_ID, UPDATE_MS, NULL, 250);

    MSG m;
    while (GetMessageW(&m, NULL, 0, 0) > 0) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    return 0;
}
#endif
