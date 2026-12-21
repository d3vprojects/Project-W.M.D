#!/usr/bin/env python3
"""
ProjectWMD — Native Fast-Boot Patcher (v0.6)
Applies 100% loose-file overrides (zero WAD modifications; delete files to revert):
  1. uidata/system/system.flw
       - Bypasses [5] Logo Screen (WMD_LogoScreen.bkm / MOV_T17 Team17Logo.wmv)
       - Bypasses [85] Intro Video (WMD_PCIntro.bkm / MOV_Intro WMDLogo.wmv)
       - Disables m_bImmediatePreload on bypassed intro/splash screens
       - Preserves [1] Legal Screen (LoadingDone handshake), [17] Has Game Booted,
         [29] Autosave (triggers JSON preload), and [4] Discover User (profile init)
  2. uidata/menus/WMD_LegalScreen.bkm
       - Shrinks Fade_Poly fade-in & fade-out animations from 100 frames (~3.4s) -> 1 frame
  3. uidata/menus/WMD_Autosave.bkm
       - Shrinks Fade_Poly fade-in & fade-out animations from 100 frames (~3.4s) -> 1 frame
"""
import json
import re
from pathlib import Path

SRC_DIR = Path("/home/mtdev/ProjectWMD/re/extracted")
GAME_DIR = Path("/mnt/HD2/SteamLibrary/steamapps/common/WormsWMD")


def load_bkm_json(path: Path) -> dict:
    raw = path.read_text("utf-8", errors="replace")
    fixed = re.sub(r'(\d+)\.(?=[,\s\]}])', r'\1.0', raw)
    return json.loads(fixed)


def shrink_fade_poly(data: dict, label: str):
    """Compress 100-frame fade-in / fade-out events on Fade_Poly down to 1-2 frames."""
    lst = data["scene"]["list"]
    for k, node in lst.items():
        if node.get("general", {}).get("m_Name") != "Fade_Poly":
            continue
        ev_list = node.get("m_pEventSystem", {}).get("list", {})
        for ek, ev in ev_list.items():
            sl = ev.get("m_scene_length", 0)
            if sl <= 5:
                continue
            anims = ev.get("list", {})
            for ak, a in anims.items():
                atype = a.get("aniType")
                if atype == 8005:  # Alpha/color lerp
                    a["m_time_start"] = 0.0
                    a["m_length"] = 1.0
                elif atype == 8026:  # Active/state toggle
                    if a.get("m_time_start", 0.0) > 1.0:
                        a["m_time_start"] = 1.0
                    a["m_length"] = 1.0
                elif atype in (8006, 8050):  # Flow output exit / trigger (1 frame after 8026 input-unlock!)
                    a["m_time_start"] = 2.0
                    a["m_length"] = 1.0
            ev["m_scene_length"] = 3
            print(f"  {label}: shrank Fade_Poly ev[{ek}] ({ev.get('m_editor_name','')}) {sl} -> 3 frames")


def patch_system_flow():
    flw = load_bkm_json(SRC_DIR / "system.flw")
    nodes = flw["list"]

    id_autosave = nodes["29"]["m_id"]  # Autosave Warning Screen (triggers JSON preload)
    id_uimode6  = nodes["6"]["m_id"]   # UI Mode -> Front End (7)

    # 1) [17] Has Game Booted (Exit) -> [29] Autosave Warning Screen (skips [5] Logo Screen / MOV_T17!)
    old_17 = nodes["17"]["links"]["0"]["m_Plug"]["m_ConnectedToID"]
    nodes["17"]["links"]["0"]["m_Plug"]["m_ConnectedToID"] = id_autosave
    print(f"  system.flw: [17] Has Game Booted Exit: 0x{old_17:08X} -> 0x{id_autosave:08X} (skipped Logo Screen / MOV_T17)")

    # 2) [4] Discover User (Found User) -> [6] UI Mode -> Front End (skips [85] Intro Video / MOV_Intro!)
    old_4 = nodes["4"]["links"]["0"]["m_Plug"]["m_ConnectedToID"]
    nodes["4"]["links"]["0"]["m_Plug"]["m_ConnectedToID"] = id_uimode6
    print(f"  system.flw: [4] Discover User Found User: 0x{old_4:08X} -> 0x{id_uimode6:08X} (skipped Intro Video / MOV_Intro)")

    # 3) Disable immediate preload on bypassed screens so engine never parses/loads them on boot
    for skip_k in ("5", "85", "21"):
        if skip_k in nodes:
            nodes[skip_k]["m_bImmediatePreload"] = False

    out = GAME_DIR / "uidata/system/system.flw"
    out.parent.mkdir(parents=True, exist_ok=True)
    compact = json.dumps(flw, separators=(",", ":"))
    out.write_text(compact, encoding="utf-8")
    print(f"SUCCESS! Wrote {out} ({len(compact):,} bytes minified)")


def patch_boot_screen(src_name: str, out_name: str):
    data = load_bkm_json(SRC_DIR / src_name)
    shrink_fade_poly(data, out_name)
    out = GAME_DIR / "uidata/menus" / out_name
    out.parent.mkdir(parents=True, exist_ok=True)
    compact = json.dumps(data, separators=(",", ":"))
    out.write_text(compact, encoding="utf-8")
    print(f"SUCCESS! Wrote {out} ({len(compact):,} bytes minified)")


def main():
    patch_system_flow()
    patch_boot_screen("wmd_legalscreen.bkm", "WMD_LegalScreen.bkm")
    patch_boot_screen("wmd_autosave.bkm", "WMD_Autosave.bkm")


if __name__ == "__main__":
    main()
