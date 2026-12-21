# ProjectWMD session state (keep < 1.5 KB; update at the end of each work session)

## Status (2026-12-20)
- Steam build via Proton (Win32 `Worms W.M.D.exe`, SteamStub; OpenGL 4.6 + Qt5 `qwindows.dll`). Ghidra project is plaintext reference (GOG image, base 0x00400000).
- **167 engine symbols** resolved dynamically at runtime (`src/core/addresses.cpp`).
- **Camera (`camera_shake`, v1.5.1)**: Unified camera mod — `Focus Return` (`+0x1A0`/`+0x7F4`), `Ignore Events` (`cs_cam_get_trackable` `0x00805993` -> `ActivityMan::GetTrackableObjects`), `Max Zoom Out` (`1.15x..1.5x` on `+0x290`), `Min Zoom In` (`0.85x..0.55x` on `+0x28C`), `Tracking Speed` (`+0x1B0`), `Smoothing` (`+0x114/+0x118`), plus additive explosion shake & incoming rumble.
- **Online Multiplayer & Safe Mode**: Full `MNU_Multiplayer` restored (Ranked/Quick/Browse/Host/Local); native `ONLINE MULTIPLAYER` popup (`MNU_OnlineWarnDialog` cloned from `MNU_QuitDialog` w/ worm + `CANCEL`/`OK` + 4 native `event[30]` OK buttons, deferred 3-tick hide) warns before connecting; `core_qol::IsOnlineSafeMode()` disables all 7 gameplay modules online while keeping `visual_remaster` active.
- **GitHub Repos (`mtdevdev`)**: Private source (`mtdevdev/ProjectWMD`) + Public releases/manifest (`mtdevdev/ProjectWMD-Releases`) + async WinHTTP update checker.
- **Visual Remaster (`visual_remaster`)**: Native GLSL 330 OpenGL post-processing (`SwapBuffers` IAT), default `Crisp Remaster`.
- **Smart AI (`smart_ai`)**: Overhaul across all 5 vanilla difficulty tiers (`0=VeryEasy .. 4=Insane`), plus `adaptive_inventory` (reconciles usable weapons via `fn_equip_is_usable` + `TeamData` ammo/delay, detects scarce/transient arsenals), `no_skip_fallback` (demotes vehicle placeholders `120..131` below hand-held/escape items, relaxes `minScoreRng`/`dangerPen` after Skip Go), and `CraftGate=3/3` (`fn_ai_craft_en_orig` `0x00728000`) blocking AI crafting when `IsCraftingDisabledForMatch()` is true.
- **Wild Modes (`wild_modes`)**: `EnforceTeamGunGameInventory`, `EnforceRussianRouletteTeam`, and `EnforceMonarchLoadout` now preserve vehicle weapon slots (`120..131`, `< WEP_VEHICLE_START`).
- **Controls Fix (`controls_fix`)**: Control Scheme dropdown always shows `Keyboard` + `Gamepad`, 10x faster hotplug, DirectInput8→XInput IAT fallback bridge, native mouse keybindings (`Right Mouse`, `Middle Mouse`, `Mouse 4/5`, `Wheel Up/Down`).
- **ProjectWMD Core (`author: MTDev`), Main Menu & Free Sandbox**:
  - Main menu redesigned (`PLAY`, bottom-right `Singleplayer` icon w/ hover glow); `On`/`Off` standardized across mods.
  - Built-in **Sandbox** Game Mode (always visible, free for 1+ players or AI): infinite timer/ammo on human turns, instant crafting, free worm switch, no 1-team insta-victory.
  - Local Lobby Freedom (empty start, `[X]` on all slots, native Worm portraits on lobby + scoreboard, AI-vs-AI spectator).
  - Native Extended Schemes (`Bouncing Worms`, `Custom Gravity`, `Wind Multiplier`, `Damage Scale`, `Worm Walk Speed`) + Rapid Play + Fast-Forward (`F`/`RShift`).
- **Weapon Fusion Sidecar (`weapon_fusion`)**: Temporarily disabled in Steam `projectwmd.ini`.
- **Mystery (`wild_modes`, `russian_roulette`)**: per-turn random 1-ammo weapon/utility (normal + crafted; crafted shown in `craftSlots[0]`), Skip Go always on, crafting/crates blocked.
- **Monarch (`wild_modes`, `monarch`)**: Worm 0 per team gets 300 HP & `1.6x` visual scale (`XGraphBasedInstance::SetScale` in `Worm::GraphicUpdate`), Skip Go + walk only on its turn, normal arsenal for other worms, instant team defeat on Monarch death (guarded against Replay1/2).

- **Weapon Panel (Local Multiplayer / Sandbox)**: Fixed turn-2+ lockout by clearing stale `g_uTeamOpenedWeaponPanel` (`g_wp_opened_team`) in `Hook_WP_GetUserTeam` and adding a 35 ms `WM_RBUTTONUP` -> `cmd=0x19` fallback in `core_qol::OnTurnLogicTick` when native `key=0x6A` stops firing on `dev!=1`.

## TODO / Known Issues
- Monitor rare `FATAL CRASH` at `0x008EB02D` (`ecx=0, fault=0x2C0`) seen once in Mystery (`[9, 71, 94]`), and verify `Sentry Gun (9)` moved to `IsUtilityOrMobility` + clean `sha=62aa3d366e` build in-game.

## Gotchas
- `TeamData`: GOG `0x698` (`dirty +0x291C`) vs Steam `0x6AC` (`dirty +0x2994`).
- `AIEquipPriorityList`: GOG `entries=+0x948 count=+0xD68` vs Steam `entries=+0x970 count=+0xDA0` (detected dynamically from `fn_aiequip_build_orig`).
- `fn_equip_is_usable` (`0x007112F0`) skips ammo checks for flagged equips; always check `TeamData` ammo>0 & delay==0 first.
- `PhysicsMan::c_pMainInstance`: `+0x9714` `WorldGravity`, `+0x971C` `WorldMaxWind`. `Worm::Rebound` = `Worm::vftable +0x158`.
- Fast-Forward MUST loop `TaskMan::TickSimulation` (`+0x20`), NEVER `RunSimTree`.
