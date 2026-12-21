#!/usr/bin/env python3
"""
ProjectWMD — Native Lobby Game Mode Selector Patcher
Injects a 100% NATIVE "Game Mode" cIP2_2DDropDown row right above "Turn Time"
in BOTH Local Lobby Settings panels via loose-file overrides:
  <game>/uidata/menus/WMD_LocalLobby.bkm
  <game>/uidata/menus/WMD_LocalMidRoundLobby.bkm
Does NOT modify wads/uidata_0.wad (delete the loose files to revert to vanilla).
"""
import copy
import json
import re
from pathlib import Path
from patch_scheme_ui import patch_scheme_editor

EXTRACTED_DIR = Path("/home/mtdev/ProjectWMD/re/extracted")
OUT_MENU_DIR  = Path("/mnt/HD2/SteamLibrary/steamapps/common/WormsWMD/uidata/menus")

SRC_LOCAL_BKM    = EXTRACTED_DIR / "WMD_LocalLobby.bkm"
SRC_MIDROUND_BKM = EXTRACTED_DIR / "WMD_LocalMidRoundLobby.bkm"

TYPE_MNU = 0x1B5A
TYPE_PLY = 0x1B5B
TYPE_TEX = 0x1B5C
TYPE_TXT = 0x1B5D
TYPE_BTN = 0x1B66
TYPE_DD  = 0x1B6A

KEY_MNU_GAME_MODE      = 6960  # 0x1B5A1B30
KEY_TXT_MODE_LABEL     = 6961  # 0x1B5D1B31
KEY_TEX_LOBBY_SCR_TRK  = 6962  # 0x1B5C1B32
KEY_TEX_LOBBY_SCR_THM  = 6963  # 0x1B5C1B33
KEY_BTN_LOBBY_SCR_UP   = 6964  # 0x1B661B34
KEY_BTN_LOBBY_SCR_DOWN = 6965  # 0x1B661B35

NDS_MODE_LIST_ID = 0x2EE202D8
NDS_MODE_ITEM_ID = 0x2EE202D9


def make_id(type_tag: int, key_num: int) -> int:
    return (type_tag << 16) | key_num


def load_bkm(path: Path) -> dict:
    raw = path.read_text("utf-8", errors="replace")
    fixed = re.sub(r'(\d+)\.(?=[,\s\]}])', r'\1.0', raw)
    return json.loads(fixed)


def patch_lobby_bkm(src_bkm: Path, out_bkm: Path, template_lst: dict):
    data = load_bkm(src_bkm)
    lst = data["scene"]["list"]

    next_key = max(int(k) for k in lst.keys()) + 1
    used_keys: set[int] = set(int(k) for k in lst.keys())
    added_nodes: dict[str, dict] = {}

    def alloc(type_tag: int, template_key: str, fixed_key: int | None = None):
        nonlocal next_key
        if fixed_key is not None:
            k = fixed_key
        else:
            while next_key in used_keys:
                next_key += 1
            k = next_key
            next_key += 1
        assert k not in used_keys, f"Duplicate BKM key allocated: {k}"
        used_keys.add(k)
        node = copy.deepcopy(template_lst[template_key])
        mid = make_id(type_tag, k)
        node["general"]["m_id"] = mid
        added_nodes[str(k)] = node
        return str(k), mid, node

    LOBBY_SETTINGS_PARENT = lst["674"]["general"]["m_ParentID"]  # 0x1B5A0142

    # Helper to slightly tighten a setting row (x=-8, width=384) to leave a clean 28px right gutter
    # inside TEX_Backer (x=[-214..+214]) for the native Lobby Settings scroll slider!
    def tighten_row_for_scrollbar(row_mid: int, row_node: dict):
        row_node["general"]["m_Rect"]["x"] = -8.0
        row_node["general"]["m_Rect"]["w"] = 384.0
        if "m_FinalPos" in row_node["general"]:
            row_node["general"]["m_FinalPos"]["x"] = -8.0
        for child in list(lst.values()) + list(added_nodes.values()):
            if child["general"]["m_ParentID"] != row_mid:
                continue
            r = child["general"].get("m_Rect")
            if not r:
                continue
            cname = child["general"]["m_Name"]
            if cname.startswith("PLY_"):
                r["w"] = 384.0
            elif cname.startswith("TXT_"):
                r["x"] = -86.0
                r["w"] = 192.0
            elif cname.startswith("DD_"):
                r["x"] = 125.0

    # Keep the 5 vanilla setting rows at full comfortable 45px pitch (-73, -118, -163, -208, -253);
    # dinput8_proxy.cpp drives virtual 5-row scrolling across Game Mode + the 5 vanilla rows.
    vanilla_row_keys = ["674", "968", "1011", "1691", "1719"]
    for rk in vanilla_row_keys:
        tighten_row_for_scrollbar(lst[rk]["general"]["m_id"], lst[rk])

    # Clone Turn Time row from WMD_LocalLobby template into Game Mode row (slot 0 at y = -73.0)
    k_row,  id_row,  mnu_mode = alloc(TYPE_MNU, "674", fixed_key=KEY_MNU_GAME_MODE)
    k_bg,   id_bg,   ply_bg   = alloc(TYPE_PLY, "16")
    k_lbl,  id_lbl,  txt_lbl  = alloc(TYPE_TXT, "683", fixed_key=KEY_TXT_MODE_LABEL)

    k_cur,  id_cur,  dd_cur   = alloc(TYPE_MNU, "888")
    k_cbg,  id_cbg,  ply_cbg  = alloc(TYPE_PLY, "898")
    k_ctxt, id_ctxt, txt_cval = alloc(TYPE_TXT, "910")
    k_carr, id_carr, tex_carr = alloc(TYPE_TEX, "18")

    k_itm,  id_itm,  dd_itm   = alloc(TYPE_MNU, "931")
    k_ibg,  id_ibg,  ply_ibg  = alloc(TYPE_PLY, "932")
    k_itxt, id_itxt, txt_ival = alloc(TYPE_TXT, "933")

    k_dd,   id_dd,   dd_mode  = alloc(TYPE_DD,  "935")
    k_foc,  id_foc,  dd_foc   = alloc(TYPE_TEX, "937")
    k_focc, id_focc, dd_focc  = alloc(TYPE_TEX, "938")

    mnu_mode["general"]["m_Name"] = "MNU_GameMode_Offline"
    mnu_mode["general"]["m_ParentID"] = LOBBY_SETTINGS_PARENT
    mnu_mode["general"]["m_Rect"]["x"] = -8.0
    mnu_mode["general"]["m_Rect"]["y"] = -73.0
    mnu_mode["general"]["m_Rect"]["w"] = 384.0
    if "m_FinalPos" in mnu_mode["general"]:
        mnu_mode["general"]["m_FinalPos"]["x"] = -8.0
    if "mnu" in mnu_mode:
        mnu_mode["mnu"]["m_ActivatorID"] = 0

    # Ensure Game Mode row and all its visible children have m_bInvisible = False
    # and match the target scene's render layer (+4 in WMD_LocalMidRoundLobby.bkm where TEX_Backer is layer 10!)
    layer_delta = lst["674"]["general"].get("m_Layer", 8) - template_lst["674"]["general"].get("m_Layer", 8)
    for n in (mnu_mode, ply_bg, txt_lbl, dd_mode, dd_cur, ply_cbg, txt_cval, tex_carr, dd_itm, ply_ibg, txt_ival, dd_foc, dd_focc):
        if layer_delta != 0 and "m_Layer" in n["general"]:
            n["general"]["m_Layer"] += layer_delta
    for n in (mnu_mode, ply_bg, txt_lbl, dd_mode, dd_cur, ply_cbg, txt_cval, tex_carr, dd_itm, ply_ibg, txt_ival):
        if "flags" in n:
            n["flags"]["m_bInvisible"] = False
    for n in (mnu_mode, ply_bg, txt_lbl, dd_mode):
        if "flags" in n:
            n["flags"]["m_bActive"] = True

    ply_bg["general"]["m_Name"] = "PLY_ModeBacker"
    ply_bg["general"]["m_ParentID"] = id_row
    ply_bg["general"]["m_Rect"]["w"] = 384.0

    txt_lbl["general"]["m_Name"] = "TXT_GameModeLabel"
    txt_lbl["general"]["m_ParentID"] = id_row
    txt_lbl["general"]["m_Rect"]["x"] = -86.0
    txt_lbl["general"]["m_Rect"]["w"] = 192.0
    txt_lbl["txt"]["m_LocaliseToken"] = ""
    txt_lbl["txt"]["m_string"] = "Game Mode"

    dd_cur["general"]["m_Name"] = "DD_ModeCurrent"
    dd_cur["general"]["m_ParentID"] = id_row
    dd_cur["nds"]["m_NDSID"]["m_DataParentID"] = id_dd
    dd_cur["nds"]["m_NDSID"]["m_FieldID"] = NDS_MODE_ITEM_ID

    ply_cbg["general"]["m_Name"] = "PLY_ModeCurBacker"
    ply_cbg["general"]["m_ParentID"] = id_cur

    txt_cval["general"]["m_Name"] = "TXT_ModeCurVal"
    txt_cval["general"]["m_ParentID"] = id_cur
    txt_cval["nds"]["m_NDSID"]["m_DataParentID"] = id_cur
    txt_cval["nds"]["m_NDSID"]["m_FieldID"] = NDS_MODE_ITEM_ID

    tex_carr["general"]["m_Name"] = "TEX_ModeDownArrow"
    tex_carr["general"]["m_ParentID"] = id_cur

    dd_itm["general"]["m_Name"] = "DD_ModeRow"
    dd_itm["general"]["m_ParentID"] = id_row
    dd_itm["nds"]["m_NDSID"]["m_DataParentID"] = id_dd
    dd_itm["nds"]["m_NDSID"]["m_FieldID"] = NDS_MODE_ITEM_ID

    ply_ibg["general"]["m_Name"] = "PLY_ModeRowBacker"
    ply_ibg["general"]["m_ParentID"] = id_itm

    txt_ival["general"]["m_Name"] = "TXT_ModeRowVal"
    txt_ival["general"]["m_ParentID"] = id_itm
    txt_ival["nds"]["m_NDSID"]["m_DataParentID"] = id_itm
    txt_ival["nds"]["m_NDSID"]["m_FieldID"] = NDS_MODE_ITEM_ID

    dd_foc["general"]["m_Name"] = "DD_ModeFocus"
    dd_foc["general"]["m_ParentID"] = id_row

    dd_focc["general"]["m_Name"] = "DD_ModeFocusCurrent"
    dd_focc["general"]["m_ParentID"] = id_row

    dd_mode["general"]["m_Name"] = "DD_GameMode"
    dd_mode["general"]["m_ParentID"] = id_row
    dd_mode["DropDown"]["m_CurrentTemplateID"] = id_cur
    dd_mode["DropDown"]["m_CurrentFocusTemplateID"] = id_focc
    dd_mode["List"]["m_TemplateID"] = id_itm
    dd_mode["List"]["m_FocusTemplateID"] = id_foc
    dd_mode["List"]["m_NDSLocalFieldID"] = NDS_MODE_ITEM_ID
    dd_mode["nds"]["m_NDSID"]["m_FieldID"] = NDS_MODE_LIST_ID

    # Tighten the Game Mode row's own DD_ children to match the vanilla rows
    tighten_row_for_scrollbar(id_row, mnu_mode)

    # --- Native Lobby Settings Scroll Slider (matching Mod Details: Track + Thumb + compact AudioArrow Up/Down) ---
    k_trk, id_trk, tex_trk = alloc(TYPE_TEX, "937", fixed_key=KEY_TEX_LOBBY_SCR_TRK)
    k_thm, id_thm, tex_thm = alloc(TYPE_TEX, "937", fixed_key=KEY_TEX_LOBBY_SCR_THM)
    k_up,  id_up,  btn_up  = alloc(TYPE_BTN, "596", fixed_key=KEY_BTN_LOBBY_SCR_UP)
    k_dn,  id_dn,  btn_dn  = alloc(TYPE_BTN, "596", fixed_key=KEY_BTN_LOBBY_SCR_DOWN)

    for tex_node, name, x, y, w, h, layer in [
        (tex_trk, "TEX_LobbyScrollTrack", 198.0, -163.0, 8.0, 174.0, 11),
        (tex_thm, "TEX_LobbyScrollThumb", 198.0, -120.0, 8.0, 120.0, 12),
    ]:
        tex_node["general"]["m_Name"] = name
        tex_node["general"]["m_ParentID"] = LOBBY_SETTINGS_PARENT
        tex_node["general"]["m_Layer"] = layer + layer_delta
        tex_node["general"]["m_Rect"] = {"x": x, "y": y, "w": w, "h": h}
        if "m_FinalPos" in tex_node["general"]:
            tex_node["general"]["m_FinalPos"]["x"] = x
            tex_node["general"]["m_FinalPos"]["y"] = y
        if "flags" in tex_node:
            tex_node["flags"]["m_bActive"] = True
            tex_node["flags"]["m_bInvisible"] = False

    for btn_node, name, x, y, angle in [
        (btn_up, "BTN_LobbyScrollUp",   198.0, -63.0,  90.0),
        (btn_dn, "BTN_LobbyScrollDown", 198.0, -263.0, 270.0),
    ]:
        btn_node["general"]["m_Name"] = name
        btn_node["general"]["m_ParentID"] = LOBBY_SETTINGS_PARENT
        btn_node["general"]["m_Layer"] = 12 + layer_delta
        btn_node["general"]["m_Rect"] = {"x": x, "y": y, "w": 33.0, "h": 36.0}
        btn_node["general"]["m_Scale"] = {"x": 0.62, "y": 0.62, "z": 1.0}
        btn_node["general"]["m_Angle"] = angle
        if "m_FinalPos" in btn_node["general"]:
            btn_node["general"]["m_FinalPos"]["x"] = x
            btn_node["general"]["m_FinalPos"]["y"] = y
        btn_node["PCListFrame"]["m_bLockedState"] = False
        btn_node["PCListFrame"]["m_LockedCallbackID"] = 0
        btn_node["focus"]["m_FocusGroup"] = -1
        btn_node["focus"]["m_FocusOrder"] = -1
        btn_node["focus"]["m_FocusLinkUpID"] = 0
        btn_node["focus"]["m_FocusLinkDownID"] = 0
        btn_node["focus"]["m_FocusLinkLeftID"] = 0
        btn_node["focus"]["m_FocusLinkRightID"] = 0
        btn_node["focus"]["m_ModifiedLockGroup"] = 0
        btn_node["focus"]["m_bFocusCasting"] = False
        btn_node["focus"]["m_bFocusLinkLeftBlocked"] = False
        btn_node["focus"]["m_bFocusLinkRightBlocked"] = False
        btn_node["focus"]["m_bFocusLinkUpBlocked"] = False
        btn_node["focus"]["m_bFocusLinkDownBlocked"] = False
        btn_node["nds"]["m_bNDSMustPrime"] = False
        btn_node["nds"]["m_NDSID"]["m_DataParentID"] = 0
        btn_node["nds"]["m_NDSID"]["m_FieldID"] = 0
        btn_node["nds"]["m_NDSID"]["m_DirtyActionGroup"] = -1
        btn_node["m_pEventSystem"] = {"list": {}}
        btn_node["flags"]["m_bActive"] = True
        btn_node["flags"]["m_bInvisible"] = False
        btn_node["flags"]["m_bClickable"] = True
        btn_node["flags"]["m_bFocusable"] = True

    # Add native [X] Remove Player button to Slot 0 (MNU_OfflinePlayer_01) by cloning key "8" from Slot 1
    if "8" in lst and any(n["general"]["m_id"] == 0x1B5A01AF for n in lst.values()):
        k_rem0, id_rem0, btn_rem0 = alloc(TYPE_BTN, "8", fixed_key=7140)
        btn_rem0["general"]["m_Name"] = "BTN_RemovePlayer_01"
        btn_rem0["general"]["m_ParentID"] = 0x1B5A01AF  # MNU_OfflinePlayer_01
        if "nds" in btn_rem0 and "m_NDSID" in btn_rem0["nds"]:
            btn_rem0["nds"]["m_NDSID"]["m_DataParentID"] = 0x1B5A01A6  # MNU_OfflinePlayerSlot_01
            btn_rem0["nds"]["m_NDSID"]["m_FieldID"] = 0x2EE2018D       # NDSPRIMER_Remove_Player

    # Add top-of-list ADD PLAYER & ADD AI buttons visible whenever Local Lobby has 0 teams
    if "428" in lst and "430" in lst and any(n["general"]["m_id"] == 0x1B5A00E0 for n in lst.values()):
        for tpl_k, fkey, bname, bx in [
            ("428", 7141, "BTN_EmptyLobbyAddPlayer", -15.0),
            ("430", 7142, "BTN_EmptyLobbyAddAI",     215.0),
        ]:
            _, _, bnode = alloc(TYPE_BTN, tpl_k, fixed_key=fkey)
            bnode["general"]["m_Name"] = bname
            bnode["general"]["m_ParentID"] = 0x1B5A00E0  # MNU_OfflinePlayerSelection
            bnode["general"]["m_Rect"]["x"] = bx
            bnode["general"]["m_Rect"]["y"] = 195.0
            if "m_FinalPos" in bnode["general"]:
                bnode["general"]["m_FinalPos"]["x"] = bx
                bnode["general"]["m_FinalPos"]["y"] = 195.0
            if "flags" in bnode:
                bnode["flags"]["m_bActive"] = True
                bnode["flags"]["m_bInvisible"] = False
                bnode["flags"]["m_bClickable"] = True
                bnode["flags"]["m_bFocusable"] = True
            if "nds" in bnode and "m_NDSID" in bnode["nds"]:
                bnode["nds"]["m_NDSID"]["m_OffsetIndex"] = 0

    patch_scheme_editor(lst, added_nodes, used_keys, scene_label=out_bkm.name)

    lst.update(added_nodes)
    all_mids = {v["general"]["m_id"] for v in lst.values()}
    for k, node in added_nodes.items():
        pid = node["general"]["m_ParentID"]
        assert pid in all_mids, f"Orphaned parent 0x{pid:08X} on key {k} ({node['general']['m_Name']})"

    loop_max = max(int(k) for k in lst.keys()) + 1
    data["scene"]["loopMax"] = loop_max

    out_bkm.parent.mkdir(parents=True, exist_ok=True)
    out_bkm.write_text(json.dumps(data, separators=(",", ":")), encoding="utf-8")
    print(f"SUCCESS! Wrote {out_bkm} ({out_bkm.stat().st_size:,} bytes, minified)")
    print(f"  Added nodes: {len(added_nodes)} (0 orphans)")
    print(f"  MNU_GameMode_Offline: 0x{id_row:08X}, DD_GameMode: 0x{id_dd:08X}, NDS=0x{NDS_MODE_LIST_ID:08X}/0x{NDS_MODE_ITEM_ID:08X}")


def main():
    template_lst = load_bkm(SRC_LOCAL_BKM)["scene"]["list"]
    patch_lobby_bkm(SRC_LOCAL_BKM, OUT_MENU_DIR / "WMD_LocalLobby.bkm", template_lst)
    # Keep WMD_LocalMidRoundLobby.bkm (ROUND 2) vanilla without an editable Game Mode row
    midround_out = OUT_MENU_DIR / "WMD_LocalMidRoundLobby.bkm"
    if midround_out.exists():
        midround_out.unlink()
        print(f"REMOVED {midround_out} (ROUND 2 stays vanilla without Game Mode)")


if __name__ == "__main__":
    main()
