// Pass-through for the system version.dll (32-bit).
// Pirates!.exe imports VERSION.dll; Windows loads this copy from the game folder first.
// Each export is a bare jump to the real function in System32 (SysWOW64 for this 32-bit
// process), so stdcall argument counts never matter.
#include <windows.h>

static FARPROC g_fn[15];
static const char* const kNames[15] = {
    "GetFileVersionInfoA",      "GetFileVersionInfoByHandle", "GetFileVersionInfoExA",
    "GetFileVersionInfoExW",    "GetFileVersionInfoSizeA",    "GetFileVersionInfoSizeExA",
    "GetFileVersionInfoSizeExW", "GetFileVersionInfoSizeW",   "GetFileVersionInfoW",
    "VerFindFileA",             "VerFindFileW",               "VerInstallFileA",
    "VerInstallFileW",          "VerQueryValueA",             "VerQueryValueW",
};

static FARPROC ResolveFailed() { return nullptr; }

void LoadRealVersionDll()
{
    wchar_t path[MAX_PATH];
    UINT n = GetSystemDirectoryW(path, MAX_PATH);
    HMODULE real = nullptr;
    if (n && n < MAX_PATH - 20) {
        lstrcatW(path, L"\\version.dll");
        real = LoadLibraryW(path);
    }
    for (int i = 0; i < 15; ++i) {
        g_fn[i] = real ? GetProcAddress(real, kNames[i]) : nullptr;
        if (!g_fn[i]) g_fn[i] = (FARPROC)ResolveFailed;
    }
}

#define FWD(i, name) \
    extern "C" __declspec(naked) void P_##name() { __asm { jmp dword ptr [g_fn + i * 4] } }

FWD(0, GetFileVersionInfoA)
FWD(1, GetFileVersionInfoByHandle)
FWD(2, GetFileVersionInfoExA)
FWD(3, GetFileVersionInfoExW)
FWD(4, GetFileVersionInfoSizeA)
FWD(5, GetFileVersionInfoSizeExA)
FWD(6, GetFileVersionInfoSizeExW)
FWD(7, GetFileVersionInfoSizeW)
FWD(8, GetFileVersionInfoW)
FWD(9, VerFindFileA)
FWD(10, VerFindFileW)
FWD(11, VerInstallFileA)
FWD(12, VerInstallFileW)
FWD(13, VerQueryValueA)
FWD(14, VerQueryValueW)
