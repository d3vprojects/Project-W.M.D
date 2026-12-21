# ProjectWMD

**ProjectWMD** is a 100% native, modular modding framework and mod loader for **Worms W.M.D** (Steam & GOG Win32 editions, via runtime AOB/RTTI resolution).

Rather than drawing an external overlay on top of the game, ProjectWMD extends Worms W.M.D's own UI engine (`cIP2_2D*`), Named Data System (`cNDS_System`), loose-file asset pipeline, and C++ gameplay internals directly via a lightweight 32-bit `dinput8.dll` proxy.

## Current Features (v0.3 — ProjectWMD Core)
- **Native DLL Loader (`dinput8.dll`):** Clean 32-bit x86 `DirectInput8Create` forwarder with byte-verified runtime hooks and `projectwmd.log` diagnostics.
- **Native `MODS` Tab & Screen:** Replaces the unused `Community` slot right above `Help & Options` (`Single Player` → `Multiplayer` → `Customisation` → **`Mods`** → `Help & Options`) via a reversible loose-file override (`uidata/menus/WMD_FrontEnd.bkm`).
- **Cleaner Main Menu:** Removes the dead ESL News Feed box and shifts the main menu buttons cleanly upward while keeping all right-hand panels centered and the profile bar anchored.
- **Main Menu Tab Toggle:** Clicking an already-open main menu tab cleanly closes its panel back to the animated castle background.
- **Native Settings Language Dropdown:** Adds a genuine `cIP2_2DDropDown` under **Help & Options → Settings** powered by custom `cNDS_System` schema entries and callbacks, supporting all 10 game languages with persistent `projectwmd.ini` storage and automatic localization of the row label and restart warning.

## Planned Modules
1. **ProjectWMD Core** *(in progress)* — Module registry, native scrollable **MODS** screen with module descriptions & enable/disable toggles.
2. **Weapon Modding** *(next major milestone)* — Reverse engineer weapon parameter tables, crafting/scheme integration, and payload classes in Ghidra to support overriding stats, adding brand-new custom weapons, and scripting custom weapon behaviors.
3. **Additional Content Modules** *(future)* — Hats, accessories, outfits, gravestones, speechbanks, vehicles, and custom maps.

## Quickstart (Build & Launch on Linux / Steam Proton)
1. In Steam, set **Worms W.M.D → Properties → Compatibility** to force **Proton** (downloads Win32 `Worms W.M.D.exe`), and set **Launch Options** to:
   ```
   WINEDLLOVERRIDES="dinput8=n,b" %command% /NOMOVIES
   ```
2. Build & deploy:
```bash
# 1. Regenerate native frontend UI override
python3 /home/mtdev/ProjectWMD/tools/patch_frontend_mods.py

# 2. Compile & deploy 32-bit dinput8.dll
make -C /home/mtdev/ProjectWMD/src/proxy clean all
cp -f /home/mtdev/ProjectWMD/build/dinput8.dll "/mnt/HD2/SteamLibrary/steamapps/common/WormsWMD/dinput8.dll"

# 3. Launch Worms W.M.D via Steam
/home/mtdev/ProjectWMD/tools/launch_worms.sh
```

## Documentation
- [`AGENTS.md`](AGENTS.md) — Architecture, AI agent guidelines, and mandatory Ghidra RE workflow.
- [`docs/OFFSETS.md`](docs/OFFSETS.md) — Ghidra-verified function addresses, vtables, struct layouts, and NDS IDs.
- [`docs/ROADMAP.md`](docs/ROADMAP.md) — Phased implementation roadmap.
- [`docs/RECON.md`](docs/RECON.md) & [`docs/DEEP_RECON.md`](docs/DEEP_RECON.md) — Binary & asset reconnaissance notes.
