// Launch settings window (replaces Unity's "911 Operator Configuration" window).
//
// Runs at the exe entry point, before Unity reads its settings. The player's choices go where
// Unity reads them, its PlayerPrefs key HKCU\Software\JutsuGames\911 Operator (screen size,
// fullscreen, graphics quality), and our own ones into 911OperatorFix.ini. Unity's window is then
// skipped (see OperatorFix.cpp); for the centred picture modes Display.cpp also passes the size on
// Unity's command line.
#include "Common.h"
#include "LauncherUI.h"

#include <stdio.h>
#include <algorithm>
#include <string>
#include <vector>

namespace {

const wchar_t kPrefsKey[] = L"Software\\JutsuGames\\911 Operator";
// Unity 5 stores each PlayerPrefs entry under "<name>_h<hash of name>".
const wchar_t kWidth[] = L"Screenmanager Resolution Width_h182942802";
const wchar_t kHeight[] = L"Screenmanager Resolution Height_h2627697771";
const wchar_t kFullscreen[] = L"Screenmanager Is Fullscreen mode_h3981298716";
const wchar_t kQuality[] = L"UnityGraphicsQuality_h1669003810";

const wchar_t* const kQualityNames[] = {L"Fastest", L"Fast", L"Simple", L"Good", L"Beautiful", L"Fantastic"};

int ReadPref(const wchar_t* name, int def)
{
    DWORD v = 0, size = sizeof(v), type = 0;
    if (RegGetValueW(HKEY_CURRENT_USER, kPrefsKey, name, RRF_RT_REG_DWORD, &type, &v, &size) == ERROR_SUCCESS)
        return (int)v;
    return def;
}

bool WritePref(HKEY key, const wchar_t* name, int value)
{
    DWORD v = (DWORD)value;
    return RegSetValueExW(key, name, 0, REG_DWORD, (const BYTE*)&v, sizeof(v)) == ERROR_SUCCESS;
}

struct Mode { int w, h; };

// Sizes the primary monitor offers, largest first.
std::vector<Mode> MonitorModes(int monW, int monH)
{
    std::vector<Mode> modes;
    DEVMODEW dm = {};
    dm.dmSize = sizeof(dm);
    for (DWORD i = 0; EnumDisplaySettingsW(nullptr, i, &dm); ++i) {
        int w = (int)dm.dmPelsWidth, h = (int)dm.dmPelsHeight;
        if (w < 1024 || h < 600) continue;
        if (std::none_of(modes.begin(), modes.end(), [&](const Mode& m) { return m.w == w && m.h == h; }))
            modes.push_back({w, h});
    }
    if (std::none_of(modes.begin(), modes.end(), [&](const Mode& m) { return m.w == monW && m.h == monH; }))
        modes.push_back({monW, monH});
    std::sort(modes.begin(), modes.end(), [](const Mode& a, const Mode& b) { return a.w != b.w ? a.w > b.w : a.h > b.h; });
    return modes;
}

std::wstring ModeText(const Mode& m)
{
    wchar_t s[48];
    _snwprintf_s(s, _countof(s), _TRUNCATE, L"%d x %d", m.w, m.h);
    return s;
}

}  // namespace

bool RunLauncher()
{
    wchar_t ini[MAX_PATH];
    IniPath(ini);
    const bool showAtLaunch = GetPrivateProfileIntW(L"Launcher", L"ShowAtLaunch", 1, ini) != 0;
    const bool shift = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;

    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    HMONITOR monH = MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi = {sizeof(mi)};
    GetMonitorInfoW(monH, &mi);
    const int monW = mi.rcMonitor.right - mi.rcMonitor.left, monHt = mi.rcMonitor.bottom - mi.rcMonitor.top;

    // Box sizes for the centred modes: full monitor height (21:9 = 43:18, like 3440x1440).
    const Mode box21 = {(monHt * 43 / 18) & ~1, monHt};
    const Mode box16 = {(monHt * 16 / 9) & ~1, monHt};

    std::vector<Mode> modes = MonitorModes(monW, monHt);
    // Window sizes: only those whose framed window (title bar included) fits the screen's work
    // area, so the bottom of the game isn't hidden below the screen or behind the taskbar.
    std::vector<Mode> windows;
    {
        const int workW = mi.rcWork.right - mi.rcWork.left, workH = mi.rcWork.bottom - mi.rcWork.top;
        std::vector<Mode> cand = modes;
        for (Mode c : {Mode{3440, 1080}, Mode{2560, 1080}, Mode{1920, 1080}, Mode{1600, 900}, Mode{1280, 720}}) cand.push_back(c);
        for (const Mode& c : cand) {
            RECT r = {0, 0, c.w, c.h};
            AdjustWindowRectEx(&r, WS_OVERLAPPEDWINDOW, FALSE, 0);
            if (r.right - r.left > workW || r.bottom - r.top > workH) continue;
            if (std::none_of(windows.begin(), windows.end(), [&](const Mode& m) { return m.w == c.w && m.h == c.h; }))
                windows.push_back(c);
        }
        std::sort(windows.begin(), windows.end(), [](const Mode& x, const Mode& y) { return x.w != y.w ? x.w > y.w : x.h > y.h; });
        if (windows.empty()) windows.push_back({1280, 720});
    }

    // The Fill-mode sizes live in our INI: in the centred modes Unity's own values hold the box
    // size, which must not become the Fill choice next time. First run: Unity's values.
    bool fullscreen = GetPrivateProfileIntW(L"Display", L"Windowed", 0, ini) == 0;
    int fullW = GetPrivateProfileIntW(L"Display", L"Width", 0, ini), fullH = GetPrivateProfileIntW(L"Display", L"Height", 0, ini);
    int winW = GetPrivateProfileIntW(L"Display", L"WindowWidth", 0, ini), winH = GetPrivateProfileIntW(L"Display", L"WindowHeight", 0, ini);
    if (fullW <= 0 || fullH <= 0) {
        int w = ReadPref(kWidth, monW), h = ReadPref(kHeight, monHt);
        if (ReadPref(kFullscreen, 1)) { fullW = w; fullH = h; } else { fullscreen = false; winW = w; winH = h; }
    }
    int quality = std::min(std::max(ReadPref(kQuality, 5), 0), 5);
    auto indexOf = [](const std::vector<Mode>& list, int w, int h) {
        for (size_t i = 0; i < list.size(); ++i) if (list[i].w == w && list[i].h == h) return (int)i;
        return 0;  // largest
    };
    int resIndex = indexOf(modes, fullW, fullH);
    int winIndex = indexOf(windows, winW, winH);

    if (showAtLaunch || shift) {
        LauncherSpec spec;
        spec.windowTitle = L"911 Operator - Ultrawide & Super-Ultrawide Fix";
        spec.gameTitle = L"911 Operator";
        spec.subtitle = L"Ultrawide & Super-Ultrawide Fix";

        LauncherChoice picture{L"Picture", {L"Fill the screen"}, (int)g_settings.picture};
        picture.items.push_back(L"21:9 centered (" + ModeText(box21) + L")");
        picture.items.push_back(L"16:9 centered (" + ModeText(box16) + L")");
        LauncherChoice display{L"Display", {L"Fullscreen", L"Windowed"}, fullscreen ? 0 : 1};
        display.showWhenChoice = 0;
        display.showWhenValue = kFill;
        LauncherChoice res{L"Resolution", {}, resIndex};
        for (const Mode& m : modes) res.items.push_back(ModeText(m));
        res.showWhenChoice = 1;
        res.showWhenValue = 0;
        LauncherChoice win{L"Window size", {}, winIndex};
        for (const Mode& m : windows) win.items.push_back(ModeText(m));
        win.showWhenChoice = 1;
        win.showWhenValue = 1;
        LauncherChoice qual{L"Graphics quality", {}, quality};
        for (const wchar_t* q : kQualityNames) qual.items.push_back(q);
        spec.choices = {picture, display, res, win, qual};
        spec.checkboxText = L"Show this window every time the game starts";
        spec.hintText = L"If you turn this off, hold Shift while the game starts to bring it back.";
        spec.checked = showAtLaunch;
        if (!ShowLauncher(g_self, spec)) {
            Log("Launcher: Quit");
            return false;
        }
        g_settings.picture = (PictureMode)spec.choices[0].selected;
        fullscreen = spec.choices[1].selected == 0;
        resIndex = spec.choices[2].selected;
        winIndex = spec.choices[3].selected;
        quality = spec.choices[4].selected;
        WritePrivateProfileStringW(L"Display", L"Picture",
                                   g_settings.picture == kWide16x9 ? L"16:9" : g_settings.picture == kUltrawide21x9 ? L"21:9" : L"Fill", ini);
        WritePrivateProfileStringW(L"Launcher", L"ShowAtLaunch", spec.checked ? L"1" : L"0", ini);
    } else {
        Log("Launcher: skipped (ShowAtLaunch=0; hold Shift while starting to open it)");
    }

    // A centred box on a monitor not wider than the box itself is just "fill".
    Mode box = g_settings.picture == kWide16x9 ? box16 : box21;
    if (g_settings.picture != kFill && box.w >= monW) {
        Log("Launcher: monitor is not wider than the centred box, using Fill");
        g_settings.picture = kFill;
    }
    const Mode full = modes.empty() ? Mode{monW, monHt} : modes[std::min(std::max(resIndex, 0), (int)modes.size() - 1)];
    const Mode window = windows[std::min(std::max(winIndex, 0), (int)windows.size() - 1)];
    auto writeInt = [&](const wchar_t* k, int v) {
        wchar_t num[16];
        _snwprintf_s(num, _countof(num), _TRUNCATE, L"%d", v);
        WritePrivateProfileStringW(L"Display", k, num, ini);
    };
    writeInt(L"Width", full.w);
    writeInt(L"Height", full.h);
    writeInt(L"WindowWidth", window.w);
    writeInt(L"WindowHeight", window.h);
    writeInt(L"Windowed", fullscreen ? 0 : 1);
    Mode m = fullscreen ? full : window;
    if (g_settings.picture != kFill) { m = box; fullscreen = false; }
    g_settings.width = m.w;
    g_settings.height = m.h;
    g_settings.windowed = !fullscreen;
    g_settings.quality = quality;

    HKEY key;
    bool ok = RegCreateKeyExW(HKEY_CURRENT_USER, kPrefsKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr) == ERROR_SUCCESS;
    if (ok) {
        ok = WritePref(key, kWidth, m.w) && WritePref(key, kHeight, m.h) && WritePref(key, kFullscreen, fullscreen ? 1 : 0) &&
             WritePref(key, kQuality, quality);
        RegCloseKey(key);
    }
    const char* pic = g_settings.picture == kFill ? "fill" : g_settings.picture == kWide16x9 ? "16:9 centered" : "21:9 centered";
    Log("Launcher: Play; picture %s, %dx%d %s, quality %S; Unity settings %s", pic, m.w, m.h,
        fullscreen ? "fullscreen" : (g_settings.picture == kFill ? "windowed" : "borderless window"), kQualityNames[quality],
        ok ? "written" : "NOT written");
    return true;
}
