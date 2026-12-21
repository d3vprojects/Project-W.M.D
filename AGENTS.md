# ProjectWMD — AI Agent & Reverse Engineering Guide

## Project Overview
**ProjectWMD** is a **100% native** modular modding framework and mod loader for **Worms W.M.D** (**Steam & GOG Win32 32-bit x86** builds, running on Windows and Linux via Steam Proton).

Everything in ProjectWMD is built directly on the game's own engine and UI primitives (`cIP2_2D*`, `cNDS_System`, loose-file overrides, and native C++ engine hooks) — **never** an external ImGui/DirectX overlay for user-facing menus.

### Modular Architecture Vision
ProjectWMD is structured into clean, self-describing modules that will eventually appear as cards/entries in the native in-game **MODS** menu:
1. **ProjectWMD Core** (`src/core/`, `src/proxy/`):
   - 32-bit `dinput8.dll` native proxy loader (`DirectInput8Create` forwarder)
   - Engine hooking & NDS (`cNDS_System`) schema extension API
   - Native UI enhancements (Main Menu cleanup, tab open/close toggle, Settings Language dropdown, native **MODS** menu)
   - Mod discovery & lifecycle (`mods/<mod_id>/mod.json`)
2. **Weapon Modding Module** *(First major gameplay focus)* (`src/modules/weapons/`):
   - Level 1: Override existing weapon stats, icons, and text per enabled mod
   - Level 2: Register brand-new custom weapon slots (icons, names, scheme integration, weapon panel)
   - Level 3: Custom weapon behaviors (`OnFire`, projectile creation, update, detonation hooks)
3. **Future Modules** *(One step at a time, after weapons)*:
   - Custom hats / accessories / outfits / gravestones / speechbanks / vehicles / maps & themes

### Language & Communication Policy
- **All project code, UI strings, logs, comments, documentation, and module metadata MUST be written in English.**
- In-game UI elements that mirror official localized settings (like the Settings `Language` label and restart notice) adapt cleanly to the active game language without mixing languages.

---

## Scope & Safety Boundaries
- Strictly legitimate game modding: native UI extensions, VFS/loose-file asset loading, and custom gameplay/weapon content.
- Never bypass DRM, license checks, or build online multiplayer cheats/exploits.
- Target offline/local/training matches and private games where all players intentionally share the same mods.
- **Never edit `wads/uidata_*.wad` in place.** The engine natively prioritizes loose files under `<game>/uidata/...` and `<game>/CommonData/...` over WAD archives, keeping all changes 100% reversible.

---

## Mandatory Reverse Engineering Rules (ALWAYS USE GHIDRA!)
**CRITICAL RULE:** Never guess C++ struct sizes, calling conventions (`__thiscall` / `__fastcall` / `__stdcall` / `__cdecl`), or vtable layouts from isolated disassembly snippets alone. **Always verify with the pre-analyzed Ghidra 12.2 project!**

### Pre-Analyzed Ghidra Project & Linux DWARF Reference
- **Project path:** `/home/mtdev/ProjectWMD/re/ghidra/worms_wmd.gpr` (`worms_wmd:/Worms W.M.D.exe`)
- **Status:** Fully analyzed and saved (1,825 MSVC RTTI classes, VS2012 types, vtables, switch tables, cross-references).
- **Linux DWARF Symbol Reference:** `/home/mtdev/ProjectWMD/re/linux_dwarf/` (extracted from the official unstripped Steam Linux x64 binary via `tools/extract_linux_dwarf.py`):
  - `symbols.txt` (53,340 demangled C++ game functions & globals)
  - `enums.txt` (831 C++ enums with exact names & integer values)
  - `classes.txt` (494 classes/structs with original member names; note x64 offsets differ from Win32 x86 — always verify exact 32-bit offsets in Ghidra!)
  - `source_files.txt` (1,368 original `.cpp`/`.h` source paths)
- **Toolchain:** Ghidra 12.2 at `/home/mtdev/tools/ghidra`, Temurin JDK 25 at `/home/mtdev/tools/jdk-25`, `pyghidra-mcp` at `/home/mtdev/.local/bin/pyghidra-mcp`.

### Fast Decompilation Workflow
1. **Quick targeted decompilation (3–5 seconds, preferred for verifying functions):**
   ```bash
   /home/mtdev/.local/share/uv/tools/pyghidra-mcp/bin/python \
     /home/mtdev/ProjectWMD/tools/ghidra_decompile.py 0x004736E0 0x004BDAF0
   ```
2. **Interactive Ghidra MCP server (`streamable-http` on `http://127.0.0.1:8000/mcp`):**
   ```bash
   /home/mtdev/ProjectWMD/tools/start_ghidra_mcp.sh headless   # or 'gui'
   ```
3. **Every time you discover a verified address, struct, vtable, or calling convention:**
   - Document it immediately in [`docs/OFFSETS.md`](docs/OFFSETS.md) with its exact Ghidra-verified signature.
   - **NEVER hardcode raw GOG hex addresses in C++ code!** Register all new functions, callsites, globals, and RTTI vtables in [`src/core/addresses.h`](src/core/addresses.h) and [`src/core/addresses.cpp`](src/core/addresses.cpp) using relocation-safe masked AOB patterns (wildcarding `.reloc` addresses and `E8`/`E9` rel32 targets) or `FindVtableByRTTI(...)` so both **Steam** and **GOG** builds (and ASLR) resolve dynamically at runtime.
   - On Steam, `Worms W.M.D.exe` uses SteamStub (`.bind`), so `DllMain` checks `addr::IsTextDecrypted()` and spawns `DeferredSteamInitThread` to wait for legitimate Steam startup before resolving & installing hooks.
   - Always verify `Resolved X/X symbols (build=STEAM)` in `projectwmd.log` after adding new hooks.

---

## Target Environment & Build Commands
- **Game Directory (Steam Proton Win32):** `/mnt/HD2/SteamLibrary/steamapps/common/WormsWMD`
- **Steam Setup:** Force Steam Play Compatibility (Proton) so Steam downloads the Win32 `Worms W.M.D.exe` (not the Linux 64-bit `Worms W.M.Dx64`), and set Steam Launch Options to:
  ```
  WINEDLLOVERRIDES="dinput8=n,b" %command% /NOMOVIES
  ```
- **Target Executable:** `Worms W.M.D.exe` (**32-bit x86** Win32, VS2012 / Qt5 / FMOD, Steam & GOG supported via runtime AOB/RTTI resolver)
- **Cross-Compiler:** `i686-w64-mingw32-g++` (`-O2 -std=c++20 -Wall -Wextra -shared -static-libgcc -static-libstdc++ -Wl,--kill-at`)
- **Build & Deploy DLL:**
  ```bash
  make -C /home/mtdev/ProjectWMD/src/proxy clean all
  cp -f /home/mtdev/ProjectWMD/build/dinput8.dll "/mnt/HD2/SteamLibrary/steamapps/common/WormsWMD/dinput8.dll"
  ```
- **Regenerate Native Frontend BKM Override:**
  ```bash
  python3 /home/mtdev/ProjectWMD/tools/patch_frontend_mods.py
  ```
- **Launch Game (Linux via Steam Proton):**
  ```bash
  /home/mtdev/ProjectWMD/tools/launch_worms.sh
  ```
- **Runtime Log & Config (in game directory):**
  - `projectwmd.log` — diagnostic log emitted by `dinput8.dll`
  - `projectwmd.ini` — persistent ProjectWMD settings (e.g. `language_id=10`)

---

## Directory Layout
```text
ProjectWMD/
├── AGENTS.md                   # This file: rules, Ghidra workflow, architecture
├── README.md                   # Project overview & quickstart
├── docs/
│   ├── OFFSETS.md              # Ghidra-verified addresses, vtables, structs, hooks
│   ├── ROADMAP.md              # Phased modular roadmap
│   ├── RECON.md                # Initial binary/asset reconnaissance
│   ├── DEEP_RECON.md           # RTTI classes, WAD format, XOM bundles
│   └── FRONTEND_MAP.md         # AllText*.bin string dump & UI map
├── re/
│   ├── ghidra/                 # Pre-analyzed Ghidra 12.2 project (worms_wmd.gpr)
│   └── extracted/              # Extracted vanilla assets (WMD_FrontEnd.bkm)
├── src/
│   ├── proxy/                  # 32-bit dinput8.dll entry point & Makefile
│   ├── core/                   # ProjectWMD Core (config, hooks, NDS, mod registry)
│   ├── game/                   # Reconstructed Worms W.M.D C++ structs & vtables
│   └── modules/                # Feature modules (weapons/, accessories/, ...)
├── tools/
│   ├── wmd.py                  # Compact helper CLI: status | build | log | find | aob | launch
│   ├── ghidra_aob.py           # Relocation-safe unique AOB generator straight from the Ghidra project
│   ├── extract_linux_dwarf.py  # Rebuilds re/linux_dwarf/ from the Steam Linux x64 binary (depot 327035)
│   ├── ghidra_decompile.py     # Fast CLI Ghidra decompiler over worms_wmd.gpr
│   ├── start_ghidra_mcp.sh     # Starts pyghidra-mcp (headless or GUI)
│   ├── patch_frontend_mods.py  # Generates loose uidata/menus/WMD_FrontEnd.bkm
│   ├── launch_worms.sh         # Deploys DLL and launches game via UMU/Proton
│   ├── inspect_game.py         # PE/import/asset inspector
│   └── dump_frontend.py        # AllText*.bin & UI dumper
├── mods/                       # Installed / sample mods (mods/<id>/mod.json)
└── build/                      # Compiled 32-bit dinput8.dll output
```
