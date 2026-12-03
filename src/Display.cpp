// Picture shape for the centred modes (launcher "Picture: 21:9 centered / 16:9 centered").
//
// Unity is started windowed at the box size with its own -popupwindow switch (borderless), and
// the settings go on its command line as well (-screen-width / -screen-height /
// -screen-fullscreen), so nothing in Unity's start-up can pick another size. We then:
//   * create the game window centred on the monitor, owned by a black full-monitor backdrop
//     window (owned windows always stay in front of their owner), so the sides are black;
//   * keep Unity's later SetWindowPos calls on the centred position;
//   * keep the backdrop in step (minimise / restore / close) and make sure the game gets focus;
//   * swallow Alt+Enter (Unity's fullscreen toggle would leave our layout).
// In "Fill" mode nothing here does anything.
#include "Common.h"

#include <string>

namespace {

bool g_active;        // a centred mode is in use
RECT g_mon;           // monitor rect
RECT g_box;           // centred game rect
HWND g_backdrop, g_game;
WNDPROC g_gameProc;

std::wstring g_cmdW;
std::string g_cmdA;

typedef LPWSTR(WINAPI* GetCommandLineW_t)();
typedef LPSTR(WINAPI* GetCommandLineA_t)();
typedef HWND(WINAPI* CreateWindowExW_t)(DWORD, LPCWSTR, LPCWSTR, DWORD, int, int, int, int, HWND, HMENU, HINSTANCE, LPVOID);
typedef BOOL(WINAPI* SetWindowPos_t)(HWND, HWND, int, int, int, int, UINT);
typedef BOOL(WINAPI* ShowWindow_t)(HWND, int);
CreateWindowExW_t g_realCreateWindowExW;
SetWindowPos_t g_realSetWindowPos;
ShowWindow_t g_realShowWindow;

LPWSTR WINAPI GetCommandLineW_Hook() { return &g_cmdW[0]; }
LPSTR WINAPI GetCommandLineA_Hook() { return &g_cmdA[0]; }

LRESULT CALLBACK BackdropProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case WM_MOUSEACTIVATE:
        if (g_game) SetForegroundWindow(g_game);  // a click on a bar hands focus to the game
        return MA_NOACTIVATE;
    case WM_ERASEBKGND: {
        RECT rc;
        GetClientRect(h, &rc);
        FillRect((HDC)w, &rc, (HBRUSH)GetStockObject(BLACK_BRUSH));
        return 1;
    }
    }
    return DefWindowProcW(h, m, w, l);
}

HWND CreateBackdrop(HINSTANCE inst)
{
    WNDCLASSW wc = {};
    wc.lpfnWndProc = BackdropProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    wc.lpszClassName = L"OperatorFixBackdrop";
    RegisterClassW(&wc);
    // Created hidden; shown without activation once the game window is up, so it can't use up
    // the foreground permission Windows grants a freshly started program.
    return CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, wc.lpszClassName, L"", WS_POPUP, g_mon.left, g_mon.top,
                           g_mon.right - g_mon.left, g_mon.bottom - g_mon.top, nullptr, nullptr, inst, nullptr);
}

LRESULT CALLBACK GameProcHook(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case WM_SYSKEYDOWN:
    case WM_SYSKEYUP:
        if (w == VK_RETURN) return 0;  // Alt+Enter
        break;
    case WM_SIZE:
        if (g_backdrop && (w == SIZE_MINIMIZED || IsWindowVisible(h)))
            g_realShowWindow(g_backdrop, w == SIZE_MINIMIZED ? SW_HIDE : SW_SHOWNOACTIVATE);
        break;
    case WM_NCDESTROY: {
        LRESULT r = CallWindowProcW(g_gameProc, h, m, w, l);
        if (g_backdrop) DestroyWindow(g_backdrop);
        g_backdrop = g_game = nullptr;
        return r;
    }
    }
    return CallWindowProcW(g_gameProc, h, m, w, l);
}

bool TakeFocus(HWND w)
{
    if (GetForegroundWindow() == w) return true;
    HWND fg = GetForegroundWindow();
    const DWORD fgThread = fg ? GetWindowThreadProcessId(fg, nullptr) : 0;
    const DWORD me = GetCurrentThreadId();
    const bool attached = fgThread && fgThread != me && AttachThreadInput(me, fgThread, TRUE);
    BringWindowToTop(w);
    SetForegroundWindow(w);
    if (attached) AttachThreadInput(me, fgThread, FALSE);
    if (GetForegroundWindow() == w) return true;
    INPUT in[2] = {};  // a synthetic Alt tap counts as fresh input and lifts the foreground lock
    in[0].type = in[1].type = INPUT_KEYBOARD;
    in[0].ki.wVk = in[1].ki.wVk = VK_MENU;
    in[1].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(1, &in[0], sizeof(INPUT));
    SetForegroundWindow(w);
    SendInput(1, &in[1], sizeof(INPUT));
    return GetForegroundWindow() == w;
}

BOOL WINAPI ShowWindow_Hook(HWND hwnd, int cmd)
{
    BOOL r = g_realShowWindow(hwnd, cmd);
    if (hwnd && hwnd == g_game && cmd != SW_HIDE && cmd != SW_MINIMIZE && cmd != SW_SHOWMINIMIZED &&
        cmd != SW_SHOWMINNOACTIVE && cmd != SW_FORCEMINIMIZE) {
        if (g_backdrop) g_realShowWindow(g_backdrop, SW_SHOWNOACTIVATE);
        static bool once;
        if (!once) {
            once = true;
            const bool had = GetForegroundWindow() == hwnd;
            const bool ok = had || TakeFocus(hwnd);
            Log("Display: game window shown; focus %s", had ? "granted by Windows" : ok ? "taken" : "still refused");
        }
    }
    return r;
}

HWND WINAPI CreateWindowExW_Hook(DWORD exStyle, LPCWSTR cls, LPCWSTR title, DWORD style, int x, int y, int w, int h,
                                 HWND parent, HMENU menu, HINSTANCE inst, LPVOID param)
{
    const bool isGame = !IS_INTRESOURCE(cls) && !lstrcmpiW(cls, L"UnityWndClass") && !g_game && !parent;
    if (!isGame) return g_realCreateWindowExW(exStyle, cls, title, style, x, y, w, h, parent, menu, inst, param);
    if (!g_active) {  // Fill mode: only remembered, for the focus hand-off in ShowWindow_Hook
        g_game = g_realCreateWindowExW(exStyle, cls, title, style, x, y, w, h, parent, menu, inst, param);
        return g_game;
    }
    g_backdrop = CreateBackdrop(inst);
    HWND hwnd = g_realCreateWindowExW(exStyle | WS_EX_APPWINDOW, cls, title, (style & ~WS_OVERLAPPEDWINDOW) | WS_POPUP,
                                      g_box.left, g_box.top, g_box.right - g_box.left, g_box.bottom - g_box.top,
                                      g_backdrop, menu, inst, param);
    if (!hwnd) {
        if (g_backdrop) DestroyWindow(g_backdrop);
        g_backdrop = nullptr;
        Log("Display: game window creation failed (%lu)", GetLastError());
        return hwnd;
    }
    g_game = hwnd;
    g_gameProc = (WNDPROC)SetWindowLongPtrW(hwnd, GWLP_WNDPROC, (LONG_PTR)GameProcHook);
    Log("Display: game window created at %ld,%ld %ldx%ld (asked %d,%d %dx%d)", g_box.left, g_box.top,
        g_box.right - g_box.left, g_box.bottom - g_box.top, x, y, w, h);
    return hwnd;
}

BOOL WINAPI SetWindowPos_Hook(HWND hwnd, HWND after, int x, int y, int w, int h, UINT flags)
{
    if (hwnd && hwnd == g_game && g_active) {
        if (!(flags & SWP_NOMOVE)) {
            int bw = g_box.right - g_box.left, bh = g_box.bottom - g_box.top;
            int cw = (flags & SWP_NOSIZE) ? bw : w, ch = (flags & SWP_NOSIZE) ? bh : h;
            x = g_mon.left + ((g_mon.right - g_mon.left) - cw) / 2;
            y = g_mon.top + ((g_mon.bottom - g_mon.top) - ch) / 2;
        }
        // Keep it in front of the backdrop rather than wherever Unity asked.
        if (!(flags & SWP_NOZORDER) && after == HWND_BOTTOM) flags |= SWP_NOZORDER;
    }
    return g_realSetWindowPos(hwnd, after, x, y, w, h, flags);
}

}  // namespace

// The chosen size always goes on Unity's command line too: Unity's own (hidden) settings window
// otherwise replaces a size it doesn't list, e.g. 2560x1440 windowed came up as 1920x1200.
static void SetCommandLine(const wchar_t* extra)
{
    g_cmdW = GetCommandLineW();
    g_cmdW += extra;
    char extraA[200];
    WideCharToMultiByte(CP_ACP, 0, extra, -1, extraA, sizeof(extraA), nullptr, nullptr);
    g_cmdA = GetCommandLineA();
    g_cmdA += extraA;
    void* dummy;
    bool ok = PatchIAT("kernel32.dll", "GetCommandLineW", (void*)GetCommandLineW_Hook, &dummy) &
              PatchIAT("kernel32.dll", "GetCommandLineA", (void*)GetCommandLineA_Hook, &dummy);
    Log("Display: Unity command line +%S%s", extra, ok ? "" : " (hook FAILED)");
}

// Unity pauses while its window isn't the active one, and when Steam (or anything else) starts
// the game Windows may refuse to bring the new window to the front: the game then sat on its
// first scene until clicked. The first time the game window is shown we make sure it is in front.
static void InstallWindowHooks()
{
    bool ok = PatchIAT("user32.dll", "CreateWindowExW", (void*)CreateWindowExW_Hook, (void**)&g_realCreateWindowExW) &
              PatchIAT("user32.dll", "SetWindowPos", (void*)SetWindowPos_Hook, (void**)&g_realSetWindowPos) &
              PatchIAT("user32.dll", "ShowWindow", (void*)ShowWindow_Hook, (void**)&g_realShowWindow);
    Log("Display: window hooks %s", ok ? "installed" : "PARTLY FAILED");
}

void DisplayInstall()
{
    wchar_t extra[200];
    const int bw = g_settings.width, bh = g_settings.height;
    if (bw <= 0 || bh <= 0) return;
    if (g_settings.picture == kFill) {
        _snwprintf_s(extra, _countof(extra), _TRUNCATE, L" -screen-fullscreen %d -screen-width %d -screen-height %d",
                     g_settings.windowed ? 0 : 1, bw, bh);
        SetCommandLine(extra);
        InstallWindowHooks();
        return;
    }
    HMONITOR mon = MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi = {sizeof(mi)};
    GetMonitorInfoW(mon, &mi);
    g_mon = mi.rcMonitor;
    const int mw = g_mon.right - g_mon.left, mh = g_mon.bottom - g_mon.top;
    if (bw > mw || bh > mh) { Log("Display: box %dx%d does not fit the monitor", bw, bh); return; }
    g_box.left = g_mon.left + (mw - bw) / 2;
    g_box.top = g_mon.top + (mh - bh) / 2;
    g_box.right = g_box.left + bw;
    g_box.bottom = g_box.top + bh;
    g_active = true;
    Log("Display: centred %dx%d on a %dx%d monitor", bw, bh, mw, mh);
    _snwprintf_s(extra, _countof(extra), _TRUNCATE, L" -popupwindow -screen-fullscreen 0 -screen-width %d -screen-height %d", bw, bh);
    SetCommandLine(extra);
    InstallWindowHooks();
}

FARPROC DisplayWrapImport(const char* name, FARPROC real)
{
    (void)name; (void)real;
    return nullptr;
}
