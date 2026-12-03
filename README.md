# 911 Operator - Ultrawide & Super-Ultrawide Fix

A fix that makes 911 Operator (PC, Steam) display properly on ultrawide (21:9) and
super-ultrawide (32:9) monitors. It is two files you drop into the game folder: no game files
are edited, and deleting them puts the game back exactly as it was.

## What it fixes
The game was built for 16:9 screens. On wider monitors:

- **Cut-off windows.** Several of the game's interface layers (the tip of the day, pop-up
  messages, credits, and others) grow with the screen's *width*. At 5120x1440 they were drawn
  about 2.7 times too large, so their tops and bottoms were cut off. The fix gives each of them
  the size it would have on a 16:9 screen of the same height.
- **Black void on the dispatch map.** The map camera's scroll limits were made for a 16:9 view.
  On a 32:9 screen the camera could show past the edge of the city map, into solid black (for
  example when jumping to a call near the edge of town). The fix keeps the view on the map; when
  you zoom out further than the map is wide, the map is centered.
- **Main menu backdrop.** The main menu is a 3D control room whose painted backdrop only covers
  about 2.16:1. Wider screens showed Unity's empty sky and ground past both sides, with a ceiling
  truss sticking out into it. The fix shows the menu room as wide as the backdrop goes, centered,
  with black at the sides.

Gameplay, calls, maps, and graphics are otherwise unchanged. The game's other screens (the duty
map, the squads and shops screen, and side panels) already spread to the screen edges and are
left as they are.

### Before and after (32:9, 5120x1440)
The tip of the day, cut off at the top before the fix:

![Tip of the day before and after the fix](screenshots/compare-tip-32x9.jpg)

The dispatch map dragged to the left edge of the city:

![Dispatch map before and after the fix](screenshots/compare-map-32x9.jpg)

The main menu:

![Main menu before and after the fix](screenshots/compare-menu-32x9.jpg)

## Install
1. Download `911OperatorFix-v<version>.zip` from the
   [Releases](https://github.com/CerealCommitter/911-Operator-Ultrawide-and-Super-Ultrawide-Fix/releases)
   page and extract it. Copy `version.dll` and `OperatorFix.Managed.dll` into the game folder,
   next to `911.exe`. For Steam, that is `<Steam library>\steamapps\common\911 Operator\`.
   Optionally copy `911OperatorFix.ini` too; it documents every setting, but the settings window
   creates it for you. (The same files are in this repository's `bin\` folder.)
2. Start the game from Steam and pick **Play 911 Operator**. The fix's settings window opens
   instead of Unity's "911 Operator Configuration" window.

**Uninstall:** delete `version.dll`, `OperatorFix.Managed.dll`, `911OperatorFix.ini`, and
`911OperatorFix.log` from the game folder.

**Supported version:** the current Steam build (game version 1.37.18, Unity 5.4.1). The fix
checks `911.exe` before changing anything; on any other build, it does nothing and logs that.
The call editor (Steam's "Launch Edit Calls!" option, `CallEditor.exe`) is not affected.

## Settings window
Opens when the game starts, before the game loads its settings, and replaces Unity's own
configuration window:

![The fix's settings window](screenshots/launcher-window.png)

- **Picture**:
  - *Fill the screen* (default): the game uses the whole monitor, with the fixes above.
  - *21:9 centered* or *16:9 centered*: the whole game in a centered borderless window of that
    shape at your monitor's full height (3440x1440 or 2560x1440 on a 1440p monitor), with black
    bars at the sides. Choose one of these if you prefer the original layout of the squads and
    shops screen and the side panels to having them spread across the full width.
- **Display** (*Fullscreen* or *Windowed*), with **Resolution** for fullscreen or **Window size**
  for windowed. Window sizes are limited to those that fit on the screen with the title bar and
  taskbar, so the bottom of the game is never cut off. Shown for
  *Fill the screen* only.
- **Graphics quality**: Fastest to Fantastic, as in Unity's window.
- **Show this window every time the game starts**: untick to start straight away with your
  saved settings. Hold **Shift** while the game starts to bring the window back.
- **Play** starts the game; **Quit** cancels the launch.

Resolution, display mode, and graphics quality are saved where the game keeps them (its Unity
settings in the registry, `HKEY_CURRENT_USER\Software\JutsuGames\911 Operator`), so the game
keeps them if the fix is removed. Unity's "Select monitor" option isn't offered; the game uses
the monitor it last used.

## Settings file
`911OperatorFix.ini` in the game folder:

```ini
[Display]
; Fill, 21:9 or 16:9 (chosen in the launcher)
Picture=Fill
; Fill: 0 = fullscreen at Width x Height, 1 = window of WindowWidth x WindowHeight
; (0 sizes = take them from the game's own settings)
Windowed=0
Width=0
Height=0
WindowWidth=0
WindowHeight=0
[Launcher]
; 0 = start the game straight away (hold Shift while starting to open the launcher)
ShowAtLaunch=1
[Debug]
; 1 = log cameras and canvases on every scene change (Ctrl+F10 logs the current scene)
Dump=0
```

`911OperatorFix.log` in the game folder records what the fix did on the last start.

## How it works
The game is a Unity 5.4 (Mono) program. `version.dll` is loaded by Windows from the game folder
in place of the system DLL of the same name (and passes every call on to it). It:

- shows the settings window at the exe's entry point, before Unity starts, and saves your
  choices where Unity reads them; the chosen size also goes on Unity's command line;
- answers Unity's configuration window with OK without showing it;
- for the centered modes, starts Unity as a borderless window and places it in the middle of
  the monitor in front of a black backdrop window;
- brings the game window to the front when it first appears (Unity pauses while its window
  isn't the active one);
- loads `OperatorFix.Managed.dll`, a small C# component, into the game once Unity's first
  scene is up. It adjusts the interface scaling, the map camera, and the menu camera at run
  time, and only when the screen is wider than 16:9.

## Building
Requires Visual Studio (C++ x86 tools), the .NET SDK (for its C# compiler), and the game
installed (the C# part is compiled against the game's own Unity assemblies; they are not
included in this repository). Run `build.cmd`; set `GAME_DIR` first if the game isn't in
`D:\SteamLibrary\steamapps\common\911 Operator`. The output goes to `bin\`.

## License
The code is released under the [MIT License](LICENSE): you can use, modify, and share it, as long as
the copyright notice stays with it. It comes with no warranty.

Not covered by the license:
- The CerealCommitter logo (`assets\logo.png` and the copy built into `version.dll`). It
  remains © CerealCommitter; if you reuse the code, use your own logo.
- The screenshots in `screenshots\`, which show the game. 911 Operator is © Jutsu Games; this
  project is not affiliated with them and contains none of the game's files or assets.
