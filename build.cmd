@echo off
rem Builds the 911 Operator fix:
rem   bin\version.dll              native part (MSVC x86)
rem   bin\OperatorFix.Managed.dll  managed helper (C# compiler from the .NET SDK, compiled
rem                                against the game's own Unity assemblies)
rem Set GAME_DIR if the game is not in the default Steam library location below.
setlocal
cd /d "%~dp0"
if not defined GAME_DIR set "GAME_DIR=D:\SteamLibrary\steamapps\common\911 Operator"
set "MANAGED=%GAME_DIR%\911_Data\Managed"
if not exist "%MANAGED%\UnityEngine.dll" (echo Game not found: set GAME_DIR & exit /b 1)
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq delims=" %%i in (`call "%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR (echo MSVC tools not found & exit /b 1)
call "%VSDIR%\VC\Auxiliary\Build\vcvars32.bat" >nul || exit /b 1
if not exist bin mkdir bin
if not exist obj mkdir obj
set CLFLAGS=/nologo /O2 /MT /W3 /std:c++17 /EHsc /GS- /DUNICODE /D_UNICODE /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS /Foobj\
rc /nologo /fo obj\resources.res src\resources.rc || exit /b 1
cl %CLFLAGS% src\OperatorFix.cpp src\Mono.cpp src\Display.cpp src\Launcher.cpp src\LauncherUI.cpp src\proxy_version.cpp obj\resources.res ^
   /LD /Febin\version.dll /link /DEF:src\version.def /SAFESEH:NO user32.lib kernel32.lib gdi32.lib advapi32.lib gdiplus.lib dwmapi.lib ole32.lib || exit /b 1
echo Built bin\version.dll

rem Managed helper: newest C# compiler in the .NET SDK, no NuGet packages needed.
set "CSC="
for /f "delims=" %%d in ('dir /b /ad /o-n "%ProgramFiles%\dotnet\sdk" 2^>nul') do if not defined CSC if exist "%ProgramFiles%\dotnet\sdk\%%d\Roslyn\bincore\csc.dll" set "CSC=%ProgramFiles%\dotnet\sdk\%%d\Roslyn\bincore\csc.dll"
if not defined CSC (echo .NET SDK C# compiler not found & exit /b 1)
dotnet "%CSC%" -nologo -noconfig -nostdlib+ -target:library -optimize+ -langversion:7.3 -out:bin\OperatorFix.Managed.dll ^
  -r:"%MANAGED%\mscorlib.dll" -r:"%MANAGED%\System.dll" -r:"%MANAGED%\UnityEngine.dll" -r:"%MANAGED%\UnityEngine.UI.dll" ^
  src\Managed\OperatorFix.cs || exit /b 1
echo Built bin\OperatorFix.Managed.dll
