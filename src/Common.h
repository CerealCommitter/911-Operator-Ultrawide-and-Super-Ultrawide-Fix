#pragma once
#include <windows.h>

extern wchar_t g_dir[MAX_PATH];  // game folder (holds the DLL and its INI), trailing backslash
extern HMODULE g_self;           // this DLL
extern HMODULE g_exe;            // 911.exe
void Log(const char* fmt, ...);
void IniPath(wchar_t (&out)[MAX_PATH]);
bool PatchIAT(const char* dll, const char* func, void* hook, void** orig);  // exe import slot

// Picture shape (launcher choice "Picture", INI [Display] Picture)
enum PictureMode { kFill = 0, kUltrawide21x9 = 1, kWide16x9 = 2 };

struct FixSettings {
    PictureMode picture = kFill;
    bool windowed = false;       // Unity windowed mode (titled window) instead of fullscreen
    int width = 0, height = 0;   // game resolution chosen in the launcher (0 = monitor size)
    int quality = -1;            // Unity graphics quality level (-1 = leave as is)
    bool debug = false;          // [Debug] Dump=1: extra scene logging from the managed helper
};
extern FixSettings g_settings;

// Launcher (Launcher.cpp): runs at the exe entry point, before Unity reads its settings.
// Returns false if the player pressed Quit.
bool RunLauncher();

// Display (Display.cpp): window placement for the centered 21:9 / 16:9 modes.
void DisplayInstall();                                     // after the launcher, before WinMain
FARPROC DisplayWrapImport(const char* name, FARPROC real);  // our wrapper or null

// Mono (Mono.cpp): loads the managed helper (OperatorFix.Managed.dll) into the game.
FARPROC MonoWrapImport(const char* name, FARPROC real);    // wraps mono exports as Unity resolves them
