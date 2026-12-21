# ProjectWMD

ProjectWMD is a native mod loader and modding framework for Worms W.M.D (Win32 Steam and GOG builds). It works through a 32-bit `dinput8.dll` proxy and loose-file overrides, so it never modifies your original `.wad` game archives and can be removed at any time by deleting the added files.

This project is strictly a mod loader. It does not replace the game and requires an official copy of Worms W.M.D. All source code is open here so anyone can inspect what `dinput8.dll` does or compile it from scratch.

## What is included

- Fast startup that skips intros and defers loading unused menu scenes until needed.
- A native Mods tab built directly into the main menu where you can enable, disable, and configure mods in-game.
- Camera overhaul with manual focus return delay, low-priority event filtering, expanded zoom bounds, tracking speed/smoothing, and additive explosion shake.
- Visual Remaster using native OpenGL 3.3 post-processing shaders.
- Hitstop for impactful explosions and heavy hits.
- Smarter AI across all difficulty tiers, with better weapon selection and inventory handling.
- Wild Modes pack including Escalation (Gun Game), Hot Potato, Mystery, and Monarch, plus a free Sandbox mode and extended scheme options (custom gravity, wind multiplier, bouncing worms, damage scale, walk speed).
- Controls fixes for mouse keybindings and gamepad/keyboard switching.
- Online Safe Mode: gameplay mods are automatically disabled in online matches to avoid desyncs, while visual mods stay active.

## Installing a release

1. Download the latest release from the [Releases](https://github.com/mtdevdev/ProjectWMD/releases/latest) page.
2. Extract the archive into your Worms W.M.D installation folder (next to `Worms W.M.D.exe`).
3. On Windows, launch the game normally.
4. On Linux or Steam Deck (Proton), set Worms W.M.D to use Proton under Steam Properties -> Compatibility, and add this to Launch Options:

```text
WINEDLLOVERRIDES="dinput8=n,b" %command% /NOMOVIES
```

## Building from source

ProjectWMD compiles to a 32-bit Windows DLL (`build/dinput8.dll`) using MinGW (`i686-w64-mingw32-g++` and `i686-w64-mingw32-gcc`):

```bash
make -C src/proxy clean all
```

Then copy `build/dinput8.dll` (along with the `mods/` folder) into your Worms W.M.D game directory.

## Online play note

ProjectWMD does not support gameplay mods in online matches yet. Clicking any online mode (Ranked, Quick Game, Server Browser, Host Game) shows a confirmation prompt, and all gameplay modules automatically switch to vanilla passthrough during online matches.

## License and disclaimer

ProjectWMD is an independent fan project and is not affiliated with or endorsed by Team17. Worms W.M.D and all original game assets belong to Team17.
