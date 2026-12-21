# ProjectWMD — Development Roadmap

## Phase 0: Reverse Engineering & Toolchain Setup
- [x] Project structure, reconnaissance scripts, and WAD/AllText decoders
- [x] Ghidra 12.2 + JDK 25 + `pyghidra-mcp` + fast CLI decompiler (`tools/ghidra_decompile.py`)
- [x] Full auto-analysis of `Worms W.M.D.exe` (Win32 x86, 1,825 RTTI classes) saved in `re/ghidra/worms_wmd.gpr`
- [x] 32-bit MinGW-w64 cross-compiler (`i686-w64-mingw32-g++`) verified

## Phase 1: ProjectWMD Core — Loader & Native UI Foundation
- [x] 32-bit `dinput8.dll` proxy forwarding `DirectInput8Create` cleanly under UMU/Proton
- [x] Loose-file UI override (`uidata/menus/WMD_FrontEnd.bkm`) verified without touching `wads/uidata_*.wad`
- [x] Native **MODS** button & panel injected cleanly into Main Menu (replacing Community)
- [x] News Feed removed and Main Menu buttons repositioned cleanly
- [x] Main Menu `cIP2_2DTabButton` toggle open/close hook (`0x012A22B0` → `0x004726C0`)
- [x] Reverse engineered `cNDS_System` (`0x004733A0`, `0x004736E0`, `0x00473F10`, `0x0046E130`, `0x004BAC70`) in Ghidra
- [x] Native **Language** `cIP2_2DDropDown` in Settings + boot-time `DetectLanguage` hook + `projectwmd.ini` persistence
- [ ] Refactor `src/proxy/dinput8_proxy.cpp` cleanly into modular `src/core/` and `src/modules/` compilation units

## Phase 2: Native Modular MODS Screen
- [x] Define `mods/<mod_id>/mod.json` manifest format (id, name, version, author, description, type, enabled)
- [x] Register built-in **ProjectWMD Core** module entry (locked/always active) alongside user-installed mods
- [x] Build a 100% native scrollable `cIP2_2DList` inside `MNU_Mods` powered by custom `cNDS_System` fields (`0x2EE202D4..D6`)
- [x] Display selected module/mod details (name, version, author, type, status, description) and native enable/disable toggle button inside `MNU_Mods`

## Phase 2.5: Game Modes Expansion (current)
- [x] Existing mods: `wild_modes`, `rapid_play`, `hitstop`, `camera_shake`
- [ ] Confirm 74/74 symbols in game log (`cs_craft_en_ui` fix deployed, unverified)
- [ ] Add more game modes (new `mods/<id>/mod.json` + Lua preferred; native module only for new engine hooks)
- [ ] Expose each new mode as a toggle/setting in `MNU_Mods`

## Phase 2.6: Weapon Fusion (next, after the modes)
- [ ] Continue developing `weapon_fusion` (`src/modules/weapon_fusion/`): hooks WpFrame/WpCell/FragBazooka are installed; extend fusion recipes and behaviors
- [ ] Settings/details UI polish for the mod in `MNU_Mods`
- [ ] Feed learnings into Phase 3 (weapon registry, `BasePayload`)

## Phase 3: Weapon Creation & Modding (Primary Gameplay Milestone)
- [ ] **RE Weapon System in Ghidra:** Trace `LegacyWeaponData`, `LegacyWeapons`, `BaseGadget`, `BasePayload`, `BazookaPayload`, `CraftingMan`, `RGScheme`, and `DataPC/Bundles/*.bdl` (`MOIK` XOM bundles)
- [ ] **Level 1 — Weapon Data Override:** Load weapon stat overrides (damage, blast radius, fuse, ammo, recoil, crafting cost) from enabled mods in `mods/`
- [ ] **Level 2 — New Custom Weapons:** Map weapon registry limits, weapon panel slots (`cIP2_WP_*`), icons, and localized names to register brand-new custom weapons
- [ ] **Level 3 — Custom Weapon Behavior:** Expose native hooks (`OnFire`, `OnUpdate`, `OnExplode`) for custom projectile and gadget mechanics

## Phase 4: Expanding Mod Support (Incremental)
- [ ] Custom Hats, Outfits & Accessories
- [ ] Custom Speechbanks & Audio Overrides
- [ ] Custom Vehicles, Schemes & Maps
