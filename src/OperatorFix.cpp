// 911 Operator - Ultrawide & Super-Ultrawide Fix: core.
//
// 911.exe (Unity 5.4.1, 32-bit) imports VERSION.dll, so Windows loads this DLL from the game
// folder. In DllMain we check the exe build, hook the exe's entry point (our launcher runs there,
// before Unity reads its settings) and replace a few of the exe's imports:
//   GetProcAddress  - Unity resolves every mono function through it; Mono.cpp wraps the ones it
//                     needs to load our managed helper into the game.
//   DialogBoxParamW - Unity's own "911 Operator Configuration" window is skipped; our launcher
//                     replaces it.
// No game file is changed. CallEditor.exe (same folder, also Unity) is left alone.
#include "Common.h"
#include "Version.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

wchar_t g_dir[MAX_PATH];
HMODULE g_self;
HMODULE g_exe;
FixSettings g_settings;

extern void LoadRealVersionDll();

static HANDLE g_log = INVALID_HANDLE_VALUE;
static CRITICAL_SECTION g_logLock;
static DWORD g_t0;

void Log(const char* fmt, ...)
{
    if (g_log == INVALID_HANDLE_VALUE) return;
    DWORD err = GetLastError();
    char buf[2048];
    int n = _snprintf_s(buf, sizeof(buf), _TRUNCATE, "[%8.3f] ", (GetTickCount() - g_t0) / 1000.0);
    va_list ap;
    va_start(ap, fmt);
    int m = _vsnprintf_s(buf + n, sizeof(buf) - n - 2, _TRUNCATE, fmt, ap);
    va_end(ap);
    n = m < 0 ? (int)strlen(buf) : n + m;
    buf[n++] = '\r';
    buf[n++] = '\n';
    EnterCriticalSection(&g_logLock);
    static DWORD written;  // cap at 16 MB so logging left on can't fill the disk
    DWORD w;
    if (written < (16u << 20)) {
        WriteFile(g_log, buf, n, &w, nullptr);
        written += n;
    }
    LeaveCriticalSection(&g_logLock);
    SetLastError(err);
}

void IniPath(wchar_t (&out)[MAX_PATH])
{
    _snwprintf_s(out, MAX_PATH, _TRUNCATE, L"%s911OperatorFix.ini", g_dir);
}

// ---------------------------------------------------------------- supported build
// Steam build of 911.exe (game v1.37.18, Unity 5.4.1f1).
static const DWORD kExeSize = 17870992;
static const DWORD kExeTimestamp = 0x57C803BA;

static bool IsSupportedBuild()
{
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    WIN32_FILE_ATTRIBUTE_DATA fa{};
    GetFileAttributesExW(path, GetFileExInfoStandard, &fa);
    auto nt = (IMAGE_NT_HEADERS*)((BYTE*)g_exe + ((IMAGE_DOS_HEADER*)g_exe)->e_lfanew);
    const wchar_t* name = wcsrchr(path, L'\\') ? wcsrchr(path, L'\\') + 1 : path;
    Log("Exe: %S, size %lu, timestamp %08lx", name, fa.nFileSizeLow, nt->FileHeader.TimeDateStamp);
    return _wcsicmp(name, L"911.exe") == 0 && fa.nFileSizeLow == kExeSize &&
           nt->FileHeader.TimeDateStamp == kExeTimestamp;
}

// ---------------------------------------------------------------- settings
static void LoadSettings()
{
    wchar_t ini[MAX_PATH], v[32];
    IniPath(ini);
    GetPrivateProfileStringW(L"Display", L"Picture", L"Fill", v, 32, ini);
    g_settings.picture = !_wcsicmp(v, L"16:9") ? kWide16x9 : !_wcsicmp(v, L"21:9") ? kUltrawide21x9 : kFill;
    g_settings.debug = GetPrivateProfileIntW(L"Debug", L"Dump", 0, ini) != 0;
}

// ---------------------------------------------------------------- import hooks
typedef FARPROC(WINAPI* GetProcAddress_t)(HMODULE, LPCSTR);
static GetProcAddress_t g_realGetProcAddress;

static FARPROC WINAPI GetProcAddress_Hook(HMODULE m, LPCSTR name)
{
    FARPROC r = g_realGetProcAddress(m, name);
    if (!r || (DWORD_PTR)name < 0x10000) return r;
    if (FARPROC w = MonoWrapImport(name, r)) return w;
    if (FARPROC w = DisplayWrapImport(name, r)) return w;
    if (strstr(name, "Dialog")) Log("GetProcAddress(%s)", name);
    return r;
}

// Unity's screen selector is a dialog from the exe's resources. Our launcher has already stored
// the player's choices where Unity reads them (its PlayerPrefs registry key). The dialog is still
// created, so Unity's own code reads and saves those settings, but it is kept off-screen and
// its Play! (OK) button is pressed as soon as it has initialised.
static DLGPROC g_unityDlgProc;
static bool g_dialogSeen;

static INT_PTR CALLBACK SelectorProc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    INT_PTR r = g_unityDlgProc(dlg, msg, wp, lp);
    if (msg == WM_INITDIALOG) {
        SetWindowPos(dlg, nullptr, -32000, -32000, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        PostMessageW(dlg, WM_COMMAND, MAKEWPARAM(IDOK, BN_CLICKED), (LPARAM)GetDlgItem(dlg, IDOK));
        Log("Unity's configuration window skipped (the launcher replaces it)");
    }
    return r;
}

static DLGPROC WrapSelector(HINSTANCE inst, const void* tmpl, DLGPROC proc, const char* api)
{
    Log("%s(inst %p, template %p)", api, inst, tmpl);
    if (g_dialogSeen || !proc || inst != (HINSTANCE)g_exe) return proc;
    g_dialogSeen = true;
    g_unityDlgProc = proc;
    return SelectorProc;
}

typedef INT_PTR(WINAPI* DialogBoxParamW_t)(HINSTANCE, LPCWSTR, HWND, DLGPROC, LPARAM);
typedef INT_PTR(WINAPI* DialogBoxParamA_t)(HINSTANCE, LPCSTR, HWND, DLGPROC, LPARAM);
typedef HWND(WINAPI* CreateDialogParamW_t)(HINSTANCE, LPCWSTR, HWND, DLGPROC, LPARAM);
typedef HWND(WINAPI* CreateDialogParamA_t)(HINSTANCE, LPCSTR, HWND, DLGPROC, LPARAM);
static DialogBoxParamW_t g_realDialogBoxParamW;
static DialogBoxParamA_t g_realDialogBoxParamA;
static CreateDialogParamW_t g_realCreateDialogParamW;
static CreateDialogParamA_t g_realCreateDialogParamA;

static INT_PTR WINAPI DialogBoxParamW_Hook(HINSTANCE i, LPCWSTR t, HWND p, DLGPROC f, LPARAM l)
{ return g_realDialogBoxParamW(i, t, p, WrapSelector(i, t, f, "DialogBoxParamW"), l); }
static INT_PTR WINAPI DialogBoxParamA_Hook(HINSTANCE i, LPCSTR t, HWND p, DLGPROC f, LPARAM l)
{ return g_realDialogBoxParamA(i, t, p, WrapSelector(i, t, f, "DialogBoxParamA"), l); }
static HWND WINAPI CreateDialogParamW_Hook(HINSTANCE i, LPCWSTR t, HWND p, DLGPROC f, LPARAM l)
{ return g_realCreateDialogParamW(i, t, p, WrapSelector(i, t, f, "CreateDialogParamW"), l); }
static HWND WINAPI CreateDialogParamA_Hook(HINSTANCE i, LPCSTR t, HWND p, DLGPROC f, LPARAM l)
{ return g_realCreateDialogParamA(i, t, p, WrapSelector(i, t, f, "CreateDialogParamA"), l); }

bool PatchIAT(const char* dll, const char* func, void* hook, void** orig)
{
    BYTE* base = (BYTE*)g_exe;
    auto nt = (IMAGE_NT_HEADERS*)(base + ((IMAGE_DOS_HEADER*)base)->e_lfanew);
    IMAGE_DATA_DIRECTORY dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir.VirtualAddress) return false;
    FARPROC target = GetProcAddress(GetModuleHandleA(dll), func);
    if (!target) return false;
    for (auto d = (IMAGE_IMPORT_DESCRIPTOR*)(base + dir.VirtualAddress); d->Name; ++d) {
        if (_stricmp((char*)(base + d->Name), dll)) continue;
        for (auto t = (IMAGE_THUNK_DATA*)(base + d->FirstThunk); t->u1.Function; ++t) {
            if (t->u1.Function != (DWORD)target) continue;
            DWORD old;
            VirtualProtect(&t->u1.Function, 4, PAGE_READWRITE, &old);
            *orig = (void*)t->u1.Function;
            t->u1.Function = (DWORD)hook;
            VirtualProtect(&t->u1.Function, 4, old, &old);
            return true;
        }
    }
    return false;
}

// ---------------------------------------------------------------- entry-point hook
// The launcher must run before Unity reads its settings, i.e. before WinMain. The exe's entry
// point is overwritten with a jump to EntryThunk; we show the launcher there, put the original
// bytes back and continue into the real entry point.
static BYTE* g_entry;
static BYTE g_entryBytes[5];

static void* __cdecl AtEntry()
{
    if (!RunLauncher()) ExitProcess(0);
    DisplayInstall();
    DWORD old;
    VirtualProtect(g_entry, sizeof(g_entryBytes), PAGE_EXECUTE_READWRITE, &old);
    memcpy(g_entry, g_entryBytes, sizeof(g_entryBytes));
    VirtualProtect(g_entry, sizeof(g_entryBytes), old, &old);
    FlushInstructionCache(GetCurrentProcess(), g_entry, sizeof(g_entryBytes));
    return g_entry;
}

static __declspec(naked) void EntryThunk()
{
    __asm {
        call AtEntry
        jmp eax
    }
}

static bool HookEntryPoint()
{
    auto nt = (IMAGE_NT_HEADERS*)((BYTE*)g_exe + ((IMAGE_DOS_HEADER*)g_exe)->e_lfanew);
    g_entry = (BYTE*)g_exe + nt->OptionalHeader.AddressOfEntryPoint;
    memcpy(g_entryBytes, g_entry, sizeof(g_entryBytes));
    DWORD old;
    if (!VirtualProtect(g_entry, sizeof(g_entryBytes), PAGE_EXECUTE_READWRITE, &old)) return false;
    g_entry[0] = 0xE9;
    *(DWORD*)(g_entry + 1) = (DWORD)((BYTE*)EntryThunk - (g_entry + 5));
    VirtualProtect(g_entry, sizeof(g_entryBytes), old, &old);
    FlushInstructionCache(GetCurrentProcess(), g_entry, sizeof(g_entryBytes));
    return true;
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID)
{
    if (reason != DLL_PROCESS_ATTACH) return TRUE;
    DisableThreadLibraryCalls(inst);
    LoadRealVersionDll();
    g_self = inst;
    g_exe = GetModuleHandleW(nullptr);
    g_t0 = GetTickCount();
    GetModuleFileNameW(inst, g_dir, MAX_PATH);
    if (wchar_t* s = wcsrchr(g_dir, L'\\')) s[1] = 0;

    // Only 911.exe writes the log (CallEditor.exe loads this DLL too and must not clobber it).
    wchar_t exePath[MAX_PATH];
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    const wchar_t* exeName = wcsrchr(exePath, L'\\') ? wcsrchr(exePath, L'\\') + 1 : exePath;
    if (_wcsicmp(exeName, L"911.exe") != 0) return TRUE;

    InitializeCriticalSection(&g_logLock);
    wchar_t logPath[MAX_PATH];
    _snwprintf_s(logPath, MAX_PATH, _TRUNCATE, L"%s911OperatorFix.log", g_dir);
    g_log = CreateFileW(logPath, GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, 0, nullptr);
    Log("911 Operator Ultrawide Fix " OPFIX_VERSION_STR " loaded");

    if (!IsSupportedBuild()) {
        Log("Unsupported 911.exe build: the fix does nothing.");
        return TRUE;
    }
    LoadSettings();
    if (!PatchIAT("kernel32.dll", "GetProcAddress", (void*)GetProcAddress_Hook, (void**)&g_realGetProcAddress)) {
        Log("Could not hook GetProcAddress: the fix does nothing.");
        return TRUE;
    }
    bool d1 = PatchIAT("user32.dll", "DialogBoxParamW", (void*)DialogBoxParamW_Hook, (void**)&g_realDialogBoxParamW);
    bool d2 = PatchIAT("user32.dll", "DialogBoxParamA", (void*)DialogBoxParamA_Hook, (void**)&g_realDialogBoxParamA);
    bool d3 = PatchIAT("user32.dll", "CreateDialogParamW", (void*)CreateDialogParamW_Hook, (void**)&g_realCreateDialogParamW);
    bool d4 = PatchIAT("user32.dll", "CreateDialogParamA", (void*)CreateDialogParamA_Hook, (void**)&g_realCreateDialogParamA);
    Log("Dialog hooks: %d %d %d %d", d1, d2, d3, d4);
    if (!HookEntryPoint()) Log("Could not hook the entry point: launcher disabled");
    Log("Hooks installed");
    return TRUE;
}
