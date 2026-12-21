#!/usr/bin/env python3
"""
ProjectWMD — Native Frontend UI Patcher (v0.5)
Injects 100% NATIVE UI extensions into Worms W.M.D via loose-file override:
  <game>/uidata/menus/WMD_FrontEnd.bkm
Does NOT modify wads/uidata_0.wad (delete the loose file to revert to vanilla).

Features patched into WMD_FrontEnd.bkm:
  1. Repurposes BTN_Community (key 32) into the native MODS tab button
  2. Hides deprecated MNU_Community (key 94), MNU_NewsFeed (key 268), MNU_UnreadNews (key 2133)
  3. Shifts the 5 main menu buttons upward cleanly while keeping panels centered & profile anchored
  4. Builds an upgraded 2-column native MODS screen:
       - Left column: scrollable cIP2_2DList with 46x46 mod icon + mod name per row
       - Right column (Details mode): 84x84 icon + bold name + author/version/type/status,
         up to 5 gallery thumbnails (< / > + counter), description, Toggle & Settings buttons
       - Right column (Settings mode): up to 5 editable per-mod setting rows + Back button
  5. Adds a 100% native Language cIP2_2DDropDown + restart notice under Help & Options -> Settings
"""
import copy
import json
import re
from pathlib import Path

SRC_BKM = Path("/home/mtdev/ProjectWMD/re/extracted/WMD_FrontEnd.bkm")
OUT_BKM = Path("/mnt/HD2/SteamLibrary/steamapps/common/WormsWMD/uidata/menus/WMD_FrontEnd.bkm")

TYPE_MNU = 0x1B5A
TYPE_PLY = 0x1B5B
TYPE_TEX = 0x1B5C
TYPE_TXT = 0x1B5D
TYPE_BTN = 0x1B66
TYPE_TAB = 0x1B67
TYPE_LST = 0x1B68
TYPE_SCR = 0x1B69
TYPE_DD  = 0x1B6A

# Fixed keys/IDs & custom NDS Field IDs shared with src/proxy/dinput8_proxy.cpp
KEY_TXT_LANG_LABEL = 6901  # 0x1B5D1AF5
KEY_TXT_LANG_WARN  = 6902  # 0x1B5D1AF6

KEY_BTN_MOD_TOGGLE = 6910  # 0x1B661AFE
KEY_TXT_MOD_DESC   = 6911  # 0x1B5D1AFF
KEY_TEX_MOD_ICON   = 6912  # 0x1B5C1B00
KEY_TEX_MOD_THUMB  = 6913  # 0x1B5C1B01
KEY_BTN_THUMB_PREV = 6914  # 0x1B661B02
KEY_BTN_THUMB_NEXT = 6915  # 0x1B661B03
KEY_BTN_MOD_CONFIG = 6917  # 0x1B661B05
KEY_TXT_MOD_NAME   = 6918  # 0x1B5D1B06
KEY_TXT_MOD_META   = 6919  # 0x1B5D1B07
KEY_TXT_MOD_HDR    = 6920  # 0x1B5D1B08
KEY_BTN_DESC_UP    = 6921  # 0x1B661B09
KEY_BTN_DESC_DOWN  = 6922  # 0x1B661B0A
KEY_TEX_SCROLL_TRK = 6923  # 0x1B5C1B0B
KEY_TEX_SCROLL_THM = 6924  # 0x1B5C1B0C

KEY_TXT_CFG_LBL_0  = 6930  # 0x1B5D1B12 .. 6934 (5 rows)
KEY_BTN_CFG_PREV_0 = 6935  # 0x1B661B17 .. 6939 (5 '<' arrows)
KEY_BTN_CFG_NEXT_0 = 6940  # 0x1B661B1C .. 6944 (5 '>' arrows)
KEY_TXT_CFG_VAL_0  = 6945  # 0x1B5D1B21 .. 6949 (5 centered value labels)
KEY_TEX_CFG_BOX_0  = 6950  # 0x1B5C1B26 .. 6954 (5 dark value pill boxes)
KEY_TXT_CFG_DESC_0 = 6966  # 0x1B5D1B36 .. 6970 (5 short setting descriptions)
KEY_TXT_CFG_SEC_0  = 6971  # 0x1B5D1B3B .. 6975 (5 bold section headers)
KEY_TXT_DESC_H_0   = 6976  # 0x1B5D1B40 .. 6981 (6 rich description headings inside viewport)
KEY_TXT_DESC_B_0   = 6982  # 0x1B5D1B46 .. 6987 (6 rich description body blocks inside viewport)
KEY_TEX_SP_BTN     = 6988  # 0x1B5C1B4C (custom icon texture for bottom-bar Singleplayer button)

NDS_LANG_LIST_ID   = 0x2EE202D2
NDS_LANG_ITEM_ID   = 0x2EE202D3
NDS_MODS_LIST_ID   = 0x2EE202D4
NDS_MODS_ROW_ID    = 0x2EE202D5
NDS_MODS_DETAIL_ID = 0x2EE202D6
NDS_MODS_ICON_ID   = 0x2EE202D7

MAIN_BTN_SHIFT_Y = 305.0  # 240.0 + 65.0 (reclaims top slot after moving Singleplayer to bottom bar)


def make_id(type_tag: int, key_num: int) -> int:
    return (type_tag << 16) | key_num


def strip_credits_click(btn_node: dict):
    if "m_pEventSystem" in btn_node and "list" in btn_node["m_pEventSystem"]:
        btn_node["m_pEventSystem"]["list"].pop("30", None)


def scale_button_events(btn_node: dict, sx: float, sy: float):
    """Scale hover/unhover animation events proportionally so scaled Panel buttons never snap back to 1.0."""
    btn_node["general"]["m_Scale"] = {"x": sx, "y": sy, "z": 1.0}
    ev = btn_node.get("m_pEventSystem", {}).get("list", {})
    for ev_key in ("7", "8"):
        if ev_key in ev and "list" in ev[ev_key]:
            for anim in ev[ev_key]["list"].values():
                for kx, ky in (("m_startx", "m_starty"), ("m_destx", "m_desty"), ("m_scalex", "m_scaley")):
                    if kx in anim:
                        anim[kx] *= sx
                    if ky in anim:
                        anim[ky] *= sy


def main():
    raw = SRC_BKM.read_text("utf-8", errors="replace")
    fixed = re.sub(r'(\d+)\.(?=[,\s\]}])', r'\1.0', raw)
    data = json.loads(fixed)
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
        node = copy.deepcopy(lst[template_key])
        mid = make_id(type_tag, k)
        node["general"]["m_id"] = mid
        added_nodes[str(k)] = node
        return str(k), mid, node

    def collect_descendants(root_mid: int) -> set[str]:
        found = set()
        queue = [root_mid]
        while queue:
            cur = queue.pop()
            for k, v in lst.items():
                g = v.get("general", {})
                if g.get("m_ParentID") == cur and k not in found:
                    found.add(k)
                    if "m_id" in g:
                        queue.append(g["m_id"])
        return found

    def hide_subtree(root_key: str):
        root_mid = lst[root_key]["general"]["m_id"]
        for dk in ({root_key} | collect_descendants(root_mid)):
            dn = lst[dk]
            dn["flags"]["m_bActive"] = False
            dn["flags"]["m_bInvisible"] = True
            dn["flags"]["m_bClickable"] = False
            dn["flags"]["m_bFocusable"] = False
            dn["flags"]["m_bAlwaysFocusable"] = False
            dn["general"]["m_Rect"]["x"] = 99999.0
            dn["general"]["m_Rect"]["y"] = 99999.0
            dn["general"]["m_Scale"] = {"x": 0.0, "y": 0.0, "z": 0.0}

    # =========================================================================
    # 1. Repurpose BTN_Community (key 32) -> MODS & Hide Deprecated Panels
    # =========================================================================
    k_mnu, id_mnu, mnu_mods = alloc(TYPE_MNU, "87")
    k_tex1, id_tex1, tex_back = alloc(TYPE_TEX, "88")
    k_tex2, id_tex2, tex_inner = alloc(TYPE_TEX, "125")
    k_mtabs, id_mtabs, mnu_mtabs = alloc(TYPE_MNU, "89")
    k_mtab1, id_mtab1, btn_mtab1 = alloc(TYPE_TAB, "106")

    btn_sp = lst["31"]
    btn_sp["TabButton"]["m_Title"] = " "
    btn_sp["TabButton"]["m_LocaliseTitleToken"] = ""
    btn_sp["TabButton"]["m_TitleWidth"] = 10.0

    # Rename Multiplayer -> PLAY
    lst["2275"]["button"]["m_Title"] = "PLAY"
    lst["2275"]["button"]["m_LocaliseTitleToken"] = ""
    lst["24"]["TabButton"]["m_Title"] = "PLAY"
    lst["24"]["TabButton"]["m_LocaliseTitleToken"] = ""

    btn_mods = lst["32"]
    id_btn = btn_mods["general"]["m_id"]
    btn_mods["TabButton"]["m_Title"] = "MODS"
    btn_mods["TabButton"]["m_LocaliseTitleToken"] = ""
    btn_mods["TabButton"]["m_TitleWidth"] = 180.0
    btn_mods["TabButton"]["m_TabMenuID"] = id_mnu

    hide_subtree("94")    # MNU_Community
    hide_subtree("268")   # MNU_NewsFeed
    hide_subtree("2133")  # MNU_UnreadNews badge

    # Show full Multiplayer sub-menu (Ranked / Quick / Host / Browse / Local)
    # when clicking PLAY; online buttons trigger the native Online Safe Mode popup.
    lst["2120"]["mnu"]["m_ActivatorID"] = 0
    lst["2482"]["mnu"]["m_ActivatorID"] = 0
    hide_subtree("2482")  # Direct-to-Local shortcut (replaced by full MNU_Multiplayer)

    # =========================================================================
    # 2. Shift Remaining 4 Main Menu Buttons Upward & Move Singleplayer to Bottom Bar
    # =========================================================================
    for bk in ("2120", "2482", "25", "32", "34"):
        lst[bk]["general"]["m_Rect"]["y"] += MAIN_BTN_SHIFT_Y
        lst[bk]["general"]["m_FinalPos"]["y"] += MAIN_BTN_SHIFT_Y
    for mk in ("24", "2275"):
        lst[mk]["general"]["m_FinalPos"]["y"] += MAIN_BTN_SHIFT_Y
    for pk in ("68", "56", "87"):
        lst[pk]["general"]["m_Rect"]["y"] -= MAIN_BTN_SHIFT_Y

    # Move BTN_SinglePlayer (key 31) to bottom-right icon row:
    # Order left-to-right: [Singleplayer (613,-401)] -> [Leaderboard SP (688,-401)] -> [Leaderboard Ranked (763,-401)]
    # Use native 67x65 "Leaderboards" button style so hit-testing matches 67x65 (not 341x60 "Normal"!)
    btn_sp["general"]["m_Style"] = "Leaderboards"
    btn_sp["general"]["m_Rect"] = {"x": 1224.0, "y": -224.0, "w": 67.0, "h": 65.0}
    btn_sp["general"]["m_FinalPos"] = {"x": 613.0, "y": -401.0}
    btn_sp["focus"]["m_bFocusCasting"] = True
    btn_sp["focus"]["m_FocusLinkUpID"] = 0
    btn_sp["focus"]["m_FocusLinkRightID"] = lst["26"]["general"]["m_id"]
    btn_sp["focus"]["m_bFocusLinkLeftBlocked"] = False
    btn_sp["focus"]["m_bFocusLinkUpBlocked"] = False

    # Keep MNU_SinglePlayer (key 20) centered at screen (201, 58) & opaque
    mnu_sp = lst["20"]
    mnu_sp["general"]["m_Rect"]["x"] = -412.0
    mnu_sp["general"]["m_Rect"]["y"] = 459.0
    mnu_sp["general"]["m_FinalPos"]["x"] = 201.0
    mnu_sp["general"]["m_FinalPos"]["y"] = 58.0
    mnu_sp["flags"]["m_bInheritColour"] = False

    # Shift GlobalChat wrapper left in case it ever activates online so it never overlaps Singleplayer
    lst["2211"]["general"]["m_Rect"]["x"] = -187.0
    lst["2211"]["general"]["m_FinalPos"]["x"] = 537.0
    lst["2137"]["general"]["m_FinalPos"]["x"] = 537.0

    # Custom icon overlay child for BTN_SinglePlayer (covers 67x65 button face, inherits hover bounce)
    k_sp_tex, id_sp_tex, tex_sp = alloc(TYPE_TEX, "1325", fixed_key=KEY_TEX_SP_BTN)
    tex_sp["general"]["m_Name"] = "TEX_SinglePlayerBtn"
    tex_sp["general"]["m_ParentID"] = btn_sp["general"]["m_id"]
    tex_sp["general"]["m_Rect"] = {"x": 0.0, "y": 0.0, "w": 68.0, "h": 66.0}
    tex_sp["general"]["m_FinalPos"] = {"x": 613.0, "y": -401.0}
    tex_sp["general"]["m_Scale"] = {"x": 1.0, "y": 1.0, "z": 1.0}
    tex_sp["general"]["m_Layer"] = 11
    tex_sp["general"]["m_ResID"] = 0
    for ck in ("0", "1", "2", "3"):
        tex_sp["general"]["m_Colours"][ck] = {"r": 1.0, "g": 1.0, "b": 1.0, "a": 1.0}
        tex_sp["general"]["m_FinalColours"][ck] = {"r": 1.0, "g": 1.0, "b": 1.0, "a": 1.0}
    tex_sp["flags"]["m_bActive"] = True
    tex_sp["flags"]["m_bInvisible"] = False
    tex_sp["flags"]["m_bClickable"] = False
    tex_sp["flags"]["m_bFocusable"] = False
    tex_sp["flags"]["m_bAlwaysFocusable"] = False
    tex_sp["flags"]["m_bInheritPos"] = True
    tex_sp["flags"]["m_bInheritScale"] = True
    tex_sp["flags"]["m_bInheritRotation"] = True
    tex_sp["flags"]["m_bInheritColour"] = False

    # Slightly enlarge & lower the animated ProjectWMD menu logo (MNU_Logo + XOM_Logo_EN)
    lst["4438"]["general"]["m_Rect"]["y"] -= 26.0
    lst["4438"]["general"]["m_FinalPos"]["y"] -= 26.0
    lst["5"]["general"]["m_Scale"] = {"x": 1.16, "y": 1.16, "z": 1.0}

    # =========================================================================
    # 3. Upgraded 2-Column Native MODS Screen (Icons, 5-Thumb Gallery, Settings)
    # =========================================================================
    mnu_mods["general"]["m_Name"] = "MNU_Mods"
    mnu_mods["general"]["m_ParentID"] = id_btn
    mnu_mods["general"]["m_Rect"]["x"] = 812.0
    mnu_mods["general"]["m_Rect"]["y"] = 295.0 - MAIN_BTN_SHIFT_Y
    mnu_mods["general"]["m_FinalPos"]["x"] = 201.0
    mnu_mods["general"]["m_FinalPos"]["y"] = 58.0

    tex_back["general"]["m_Name"] = "TEX_ModsBacking"
    tex_back["general"]["m_ParentID"] = id_mnu

    tex_inner["general"]["m_Name"] = "TEX_ModsTabPanel"
    tex_inner["general"]["m_ParentID"] = id_mnu

    k_mc, id_mc, mnu_mcontent = alloc(TYPE_MNU, "112")
    mnu_mcontent["general"]["m_Name"] = "MNU_ModsContent"
    mnu_mcontent["general"]["m_ParentID"] = id_mnu
    mnu_mcontent["mnu"]["m_ActivatorID"] = 0

    # Native top tab bar (identical to Customisation / Help & Options; future tabs can be
    # added as children of MNU_Tabs_Mods at x = -224.0, 3.0, ... with m_TabButtonGroup = 8)
    mnu_mtabs["general"]["m_Name"] = "MNU_Tabs_Mods"
    mnu_mtabs["general"]["m_ParentID"] = id_mnu
    mnu_mtabs["general"]["m_Rect"]["y"] = 322.0
    mnu_mtabs["general"]["m_FinalPos"]["y"] = 380.0

    btn_mtab1["general"]["m_Name"] = "BTN_ModsTab_01"
    btn_mtab1["general"]["m_ParentID"] = id_mtabs
    btn_mtab1["TabButton"]["m_Title"] = "MODS"
    btn_mtab1["TabButton"]["m_LocaliseTitleToken"] = ""
    btn_mtab1["TabButton"]["m_TitleWidth"] = 84.0
    btn_mtab1["TabButton"]["m_TabButtonGroup"] = 8
    btn_mtab1["TabButton"]["m_TabMenuID"] = id_mc
    btn_mtab1["TabButton"]["m_bFirstTab"] = True
    btn_mtab1["focus"]["m_FocusLinkLeftID"] = 0
    btn_mtab1["focus"]["m_FocusLinkRightID"] = 0
    btn_mtab1["focus"]["m_FocusLinkUpID"] = 0
    btn_mtab1["focus"]["m_FocusLinkDownID"] = 0

    # --- Left Column: Scrollable List with 46x46 Mod Icon + Name per row ---
    k_msel, id_msel, mnu_msel = alloc(TYPE_MNU, "370")
    k_mlbg, id_mlbg, tex_mlbg = alloc(TYPE_TEX, "394")
    k_mlhb, id_mlhb, tex_mlhb = alloc(TYPE_TEX, "373")
    k_mltt, id_mltt, txt_mltt = alloc(TYPE_TXT, "393")
    k_mscr, id_mscr, scr_mods = alloc(TYPE_SCR, "372")
    k_mlst, id_mlst, lt_mods  = alloc(TYPE_LST, "385")
    k_msld, id_msld, lt_msel  = alloc(TYPE_PLY, "386")
    k_mfoc, id_mfoc, lt_mfoc  = alloc(TYPE_TEX, "388")
    k_mrow, id_mrow, lt_mrow  = alloc(TYPE_MNU, "389")
    k_mrbg, id_mrbg, ply_mrbg = alloc(TYPE_PLY, "390")
    k_mric, id_mric, tex_mric = alloc(TYPE_TEX, "1325")  # 46x46 row icon (cloned from TEX_TopicThumbnail_01)
    k_mrnm, id_mrnm, txt_mrnm = alloc(TYPE_TXT, "391")

    mnu_msel["general"]["m_Name"] = "MNU_ModsSelection"
    mnu_msel["general"]["m_ParentID"] = id_mc
    mnu_msel["mnu"]["m_ActivatorID"] = 0

    tex_mlbg["general"]["m_Name"] = "TEX_ModsListBg"
    tex_mlbg["general"]["m_ParentID"] = id_msel

    tex_mlhb["general"]["m_Name"] = "TEX_ModsListHeaderBg"
    tex_mlhb["general"]["m_ParentID"] = id_msel

    txt_mltt["general"]["m_Name"] = "TXT_ModsListTitle"
    txt_mltt["general"]["m_ParentID"] = id_msel
    txt_mltt["txt"]["m_LocaliseToken"] = ""
    txt_mltt["txt"]["m_string"] = "MODS"

    scr_mods["general"]["m_Name"] = "SCR_Mods"
    scr_mods["general"]["m_ParentID"] = id_msel
    scr_mods["ScrollBar"]["m_ControlledItemID"] = id_mlst

    lt_mods["general"]["m_Name"] = "LT_Mods"
    lt_mods["general"]["m_ParentID"] = id_msel
    lt_mods["List"]["m_TemplateID"] = id_mrow
    lt_mods["List"]["m_FocusTemplateID"] = id_mfoc
    lt_mods["List"]["m_SelectTemplateID"] = id_msld
    lt_mods["List"]["m_NDSLocalFieldID"] = 0
    lt_mods["nds"]["m_NDSID"]["m_FieldID"] = NDS_MODS_LIST_ID
    lt_mods["nds"]["m_NDSID"]["m_SendToOnAcceptID"] = 0
    lt_mods["nds"]["m_NDSID"]["m_DirtyActionGroup"] = -1

    # Taller 62px rows (56px card + 6px gap) to fit 46x46 mod icon cleanly
    lt_msel["general"]["m_Name"] = "LT_ModsSelected"
    lt_msel["general"]["m_ParentID"] = id_mlst
    lt_msel["general"]["m_Rect"] = {"h": 56.0, "w": 382.0, "x": 0.0, "y": 225.0}

    lt_mfoc["general"]["m_Name"] = "LT_ModsFocused"
    lt_mfoc["general"]["m_ParentID"] = id_mlst
    lt_mfoc["general"]["m_Rect"] = {"h": 56.0, "w": 382.0, "x": 0.0, "y": 225.0}

    lt_mrow["general"]["m_Name"] = "LT_ModsRow"
    lt_mrow["general"]["m_ParentID"] = id_mlst
    lt_mrow["general"]["m_Rect"] = {"h": 62.0, "w": 382.0, "x": 0.0, "y": 225.0}
    lt_mrow["nds"]["m_NDSID"]["m_DataParentID"] = id_mlst
    lt_mrow["nds"]["m_NDSID"]["m_FieldID"] = NDS_MODS_ROW_ID

    ply_mrbg["general"]["m_Name"] = "PLY_ModsRowBg"
    ply_mrbg["general"]["m_ParentID"] = id_mrow
    ply_mrbg["general"]["m_Rect"] = {"h": 56.0, "w": 382.0, "x": 0.0, "y": 0.0}

    tex_mric["general"]["m_Name"] = "TEX_ModsRowIcon"
    tex_mric["general"]["m_ParentID"] = id_mrow
    tex_mric["general"]["m_Layer"] = 12
    tex_mric["general"]["m_Rect"] = {"h": 46.0, "w": 46.0, "x": -158.0, "y": 0.0}
    tex_mric["flags"]["m_bInheritScissor"] = True
    tex_mric["nds"]["m_NDSID"]["m_DataParentID"] = id_mrow
    tex_mric["nds"]["m_NDSID"]["m_FieldID"] = NDS_MODS_ICON_ID

    txt_mrnm["general"]["m_Name"] = "TXT_ModsRowName"
    txt_mrnm["general"]["m_ParentID"] = id_mrow
    txt_mrnm["general"]["m_Layer"] = 12
    txt_mrnm["general"]["m_Rect"] = {"h": 40.0, "w": 300.0, "x": 22.0, "y": 12.0}
    txt_mrnm["txt"]["m_LocaliseToken"] = ""
    txt_mrnm["txt"]["m_string"] = "ProjectWMD Core"
    txt_mrnm["nds"]["m_NDSID"]["m_DataParentID"] = id_mrow
    txt_mrnm["nds"]["m_NDSID"]["m_FieldID"] = NDS_MODS_ROW_ID

    # --- Right Column: Identity Header, 5-Thumb Gallery, Description, Settings View ---
    k_mdbg, id_mdbg, tex_mdbg = alloc(TYPE_TEX, "392")
    k_mdhb, id_mdhb, tex_mdhb = alloc(TYPE_TEX, "207")
    k_mdtt, id_mdtt, txt_mdtt = alloc(TYPE_TXT, "209", fixed_key=KEY_TXT_MOD_HDR)

    tex_mdbg["general"]["m_Name"] = "TEX_ModsDetailBg"
    tex_mdbg["general"]["m_ParentID"] = id_mc

    tex_mdhb["general"]["m_Name"] = "TEX_ModsDetailHeaderBg"
    tex_mdhb["general"]["m_ParentID"] = id_mc

    txt_mdtt["general"]["m_Name"] = "TXT_ModsDetailTitle"
    txt_mdtt["general"]["m_ParentID"] = id_mc
    txt_mdtt["txt"]["m_LocaliseToken"] = ""
    txt_mdtt["txt"]["m_string"] = "DETAILS"

    # Top Identity Block: 78x78 Icon on left + Bold Name + Tightly-spaced Author/Version/Status
    k_dico, id_dico, tex_dico = alloc(TYPE_TEX, "1325", fixed_key=KEY_TEX_MOD_ICON)
    tex_dico["general"]["m_Name"] = "TEX_ModDetailIcon"
    tex_dico["general"]["m_ParentID"] = id_mc
    tex_dico["general"]["m_Layer"] = 11
    tex_dico["general"]["m_Rect"] = {"h": 78.0, "w": 78.0, "x": -56.0, "y": 212.0}
    tex_dico["nds"]["m_NDSID"]["m_DataParentID"] = 0
    tex_dico["nds"]["m_NDSID"]["m_FieldID"] = 0

    k_dnam, id_dnam, txt_dnam = alloc(TYPE_TXT, "391", fixed_key=KEY_TXT_MOD_NAME)
    txt_dnam["general"]["m_Name"] = "TXT_ModDetailName"
    txt_dnam["general"]["m_ParentID"] = id_mc
    txt_dnam["general"]["m_Layer"] = 11
    txt_dnam["general"]["m_Rect"] = {"h": 34.0, "w": 556.0, "x": 282.0, "y": 248.0}
    txt_dnam["txt"]["m_FontID"] = 590283755
    txt_dnam["txt"]["m_Align"] = 0
    txt_dnam["txt"]["m_shadow"] = True
    txt_dnam["txt"]["m_LocaliseToken"] = ""
    txt_dnam["txt"]["m_string"] = "ProjectWMD Core"
    txt_dnam["nds"]["m_NDSID"]["m_DataParentID"] = 0
    txt_dnam["nds"]["m_NDSID"]["m_FieldID"] = 0

    k_dmta, id_dmta, txt_dmta = alloc(TYPE_TXT, "1326", fixed_key=KEY_TXT_MOD_META)
    txt_dmta["general"]["m_Name"] = "TXT_ModDetailMeta"
    txt_dmta["general"]["m_ParentID"] = id_mc
    txt_dmta["general"]["m_Layer"] = 11
    txt_dmta["general"]["m_Rect"] = {"h": 52.0, "w": 556.0, "x": 282.0, "y": 194.0}
    txt_dmta["txt"]["m_FontID"] = 590283782
    txt_dmta["txt"]["m_Align"] = 0
    txt_dmta["txt"]["m_nLineSpace"] = 3
    txt_dmta["txt"]["m_wrappable"] = True
    txt_dmta["txt"]["m_LocaliseToken"] = ""
    txt_dmta["txt"]["m_string"] = ""
    txt_dmta["nds"]["m_NDSID"]["m_DataParentID"] = 0
    txt_dmta["nds"]["m_NDSID"]["m_FieldID"] = 0

    # Unified GPU-Scissored Scroll Viewport for MOD DETAILS (Thumbnail + < / > + Full Description scroll together!)
    k_vp, id_vp, mnu_vp = alloc(TYPE_MNU, "112")
    mnu_vp["general"]["m_Name"] = "MNU_ModDetailViewport"
    mnu_vp["general"]["m_ParentID"] = id_mc
    mnu_vp["general"]["m_Layer"] = 11
    mnu_vp["general"]["m_Rect"] = {"h": 350.0, "w": 640.0, "x": 216.0, "y": -13.0}
    mnu_vp["general"]["m_bScissorable"] = True
    mnu_vp["flags"]["m_bInheritScissor"] = True
    mnu_vp["mnu"]["m_ActivatorID"] = 0

    # Full-width 608x342 (16:9) Thumbnail Gallery INSIDE the scissored viewport
    k_thmb, id_thmb, tex_thmb = alloc(TYPE_TEX, "1325", fixed_key=KEY_TEX_MOD_THUMB)
    tex_thmb["general"]["m_Name"] = "TEX_ModThumbMain"
    tex_thmb["general"]["m_ParentID"] = id_vp
    tex_thmb["general"]["m_Layer"] = 11
    tex_thmb["general"]["m_Rect"] = {"h": 342.0, "w": 608.0, "x": 2.0, "y": 0.0}
    tex_thmb["flags"]["m_bInheritScissor"] = True
    tex_thmb["nds"]["m_NDSID"]["m_DataParentID"] = 0
    tex_thmb["nds"]["m_NDSID"]["m_FieldID"] = 0

    # Clone native 33x36 AudioArrow buttons (2398 = left '<', 2397 = right '>') & strip all audio/focus/lock refs
    def clean_arrow_btn(btn, name, x, y, parent_id=id_mc, angle=None, scale=1.0, inherit_scissor=False):
        btn["general"]["m_Name"] = name
        btn["general"]["m_ParentID"] = parent_id
        btn["general"]["m_Layer"] = 12
        btn["general"]["m_Rect"] = {"h": 36.0, "w": 33.0, "x": x, "y": y}
        btn["general"]["m_Scale"] = {"x": scale, "y": scale, "z": 1.0}
        btn["flags"]["m_bInheritScissor"] = inherit_scissor
        if angle is not None:
            btn["general"]["m_Angle"] = angle
        btn["PCListFrame"]["m_bLockedState"] = False
        btn["PCListFrame"]["m_LockedCallbackID"] = 0
        btn["focus"]["m_FocusGroup"] = -1
        btn["focus"]["m_FocusOrder"] = -1
        btn["focus"]["m_FocusLinkUpID"] = 0
        btn["focus"]["m_FocusLinkDownID"] = 0
        btn["focus"]["m_FocusLinkLeftID"] = 0
        btn["focus"]["m_FocusLinkRightID"] = 0
        btn["focus"]["m_ModifiedLockGroup"] = 0
        btn["focus"]["m_bFocusCasting"] = False
        btn["focus"]["m_bFocusLinkLeftBlocked"] = False
        btn["focus"]["m_bFocusLinkRightBlocked"] = False
        btn["focus"]["m_bFocusLinkUpBlocked"] = False
        btn["focus"]["m_bFocusLinkDownBlocked"] = False
        btn["nds"]["m_bNDSMustPrime"] = False
        btn["nds"]["m_NDSID"]["m_DataParentID"] = 0
        btn["nds"]["m_NDSID"]["m_FieldID"] = 0
        btn["nds"]["m_NDSID"]["m_DirtyActionGroup"] = -1

    k_tprv, id_tprv, btn_tprv = alloc(TYPE_BTN, "2398", fixed_key=KEY_BTN_THUMB_PREV)
    clean_arrow_btn(btn_tprv, "BTN_ThumbPrev", -276.0, 0.0, parent_id=id_vp, inherit_scissor=True)

    k_tnxt, id_tnxt, btn_tnxt = alloc(TYPE_BTN, "2397", fixed_key=KEY_BTN_THUMB_NEXT)
    clean_arrow_btn(btn_tnxt, "BTN_ThumbNext", 280.0, 0.0, parent_id=id_vp, inherit_scissor=True)

    # Full untruncated description body INSIDE the scissored viewport (acts as NDS selection trigger)
    k_mddt, id_mddt, txt_mddt = alloc(TYPE_TXT, "1326", fixed_key=KEY_TXT_MOD_DESC)
    txt_mddt["general"]["m_Name"] = "TXT_ModsDetailBody"
    txt_mddt["general"]["m_ParentID"] = id_vp
    txt_mddt["general"]["m_Layer"] = 11
    txt_mddt["general"]["m_Rect"] = {"h": 1200.0, "w": 600.0, "x": 2.0, "y": -787.0}
    txt_mddt["flags"]["m_bInheritScissor"] = True
    txt_mddt["txt"]["m_FontID"] = 590283782
    txt_mddt["txt"]["m_nLineSpace"] = 4
    txt_mddt["txt"]["m_wrappable"] = True
    txt_mddt["txt"]["m_LocaliseToken"] = ""
    txt_mddt["txt"]["m_string"] = ""
    txt_mddt["nds"]["m_NDSID"]["m_DataParentID"] = id_mlst
    txt_mddt["nds"]["m_NDSID"]["m_FieldID"] = NDS_MODS_DETAIL_ID

    # Rich Description Blocks INSIDE the scissored viewport: 6 bold Headings (# / ##) + 6 Body paragraphs
    for i in range(6):
        _, _, txt_rh = alloc(TYPE_TXT, "391", fixed_key=KEY_TXT_DESC_H_0 + i)
        txt_rh["general"]["m_Name"] = f"TXT_RichDescHeading_{i}"
        txt_rh["general"]["m_ParentID"] = id_vp
        txt_rh["general"]["m_Layer"] = 11
        txt_rh["general"]["m_Rect"] = {"h": 34.0, "w": 600.0, "x": 2.0, "y": -2000.0}
        txt_rh["flags"]["m_bInheritScissor"] = True
        txt_rh["txt"]["m_FontID"] = 590283755
        txt_rh["txt"]["m_Align"] = 0
        txt_rh["txt"]["m_shadow"] = True
        txt_rh["txt"]["m_LocaliseToken"] = ""
        txt_rh["txt"]["m_string"] = ""
        txt_rh["nds"]["m_NDSID"]["m_DataParentID"] = 0
        txt_rh["nds"]["m_NDSID"]["m_FieldID"] = 0

        _, _, txt_rb = alloc(TYPE_TXT, "1326", fixed_key=KEY_TXT_DESC_B_0 + i)
        txt_rb["general"]["m_Name"] = f"TXT_RichDescBody_{i}"
        txt_rb["general"]["m_ParentID"] = id_vp
        txt_rb["general"]["m_Layer"] = 11
        txt_rb["general"]["m_Rect"] = {"h": 600.0, "w": 600.0, "x": 2.0, "y": -2000.0}
        txt_rb["flags"]["m_bInheritScissor"] = True
        txt_rb["txt"]["m_FontID"] = 590283782
        txt_rb["txt"]["m_Align"] = 0
        txt_rb["txt"]["m_nLineSpace"] = 4
        txt_rb["txt"]["m_wrappable"] = True
        txt_rb["txt"]["m_LocaliseToken"] = ""
        txt_rb["txt"]["m_string"] = ""
        txt_rb["nds"]["m_NDSID"]["m_DataParentID"] = 0
        txt_rb["nds"]["m_NDSID"]["m_FieldID"] = 0

    # Right-edge scrollbar track, sliding thumb, and native Up/Down scroll arrows (outside scissor viewport)
    _, _, tex_strk = alloc(TYPE_TEX, "1325", fixed_key=KEY_TEX_SCROLL_TRK)
    tex_strk["general"]["m_Name"] = "TEX_DescScrollTrack"
    tex_strk["general"]["m_ParentID"] = id_mc
    tex_strk["general"]["m_Layer"] = 11
    tex_strk["general"]["m_Rect"] = {"h": 266.0, "w": 8.0, "x": 554.0, "y": -13.0}
    tex_strk["nds"]["m_NDSID"]["m_DataParentID"] = 0
    tex_strk["nds"]["m_NDSID"]["m_FieldID"] = 0

    _, _, tex_sthm = alloc(TYPE_TEX, "1325", fixed_key=KEY_TEX_SCROLL_THM)
    tex_sthm["general"]["m_Name"] = "TEX_DescScrollThumb"
    tex_sthm["general"]["m_ParentID"] = id_mc
    tex_sthm["general"]["m_Layer"] = 12
    tex_sthm["general"]["m_Rect"] = {"h": 80.0, "w": 8.0, "x": 554.0, "y": 80.0}
    tex_sthm["nds"]["m_NDSID"]["m_DataParentID"] = 0
    tex_sthm["nds"]["m_NDSID"]["m_FieldID"] = 0

    _, _, btn_scru = alloc(TYPE_BTN, "2397", fixed_key=KEY_BTN_DESC_UP)
    clean_arrow_btn(btn_scru, "BTN_DescScrollUp", 554.0, 142.0, parent_id=id_mc, angle=90.0, scale=0.72)

    _, _, btn_scrd = alloc(TYPE_BTN, "2397", fixed_key=KEY_BTN_DESC_DOWN)
    clean_arrow_btn(btn_scrd, "BTN_DescScrollDown", 554.0, -168.0, parent_id=id_mc, angle=270.0, scale=0.72)

    # 5 Scrollable Native Mod Setting Slots: Section Header OR [ Label + Short Desc ]   [ < ] [ Value Pill ] [ > ]
    for i in range(5):
        row_y = 128.0 - i * 62.0
        _, _, txt_csec = alloc(TYPE_TXT, "391", fixed_key=KEY_TXT_CFG_SEC_0 + i)
        txt_csec["general"]["m_Name"] = f"TXT_ModCfgSection_{i}"
        txt_csec["general"]["m_ParentID"] = id_mc
        txt_csec["general"]["m_Layer"] = 12
        txt_csec["general"]["m_Rect"] = {"h": 34.0, "w": 560.0, "x": 190.0, "y": row_y + 4.0}
        txt_csec["txt"]["m_FontID"] = 590283755
        txt_csec["txt"]["m_Align"] = 0
        txt_csec["txt"]["m_shadow"] = True
        txt_csec["txt"]["m_LocaliseToken"] = ""
        txt_csec["txt"]["m_string"] = ""
        txt_csec["nds"]["m_NDSID"]["m_DataParentID"] = 0
        txt_csec["nds"]["m_NDSID"]["m_FieldID"] = 0

        _, _, txt_clbl = alloc(TYPE_TXT, "391", fixed_key=KEY_TXT_CFG_LBL_0 + i)
        txt_clbl["general"]["m_Name"] = f"TXT_ModCfgLabel_{i}"
        txt_clbl["general"]["m_ParentID"] = id_mc
        txt_clbl["general"]["m_Layer"] = 12
        txt_clbl["general"]["m_Rect"] = {"h": 30.0, "w": 320.0, "x": 70.0, "y": row_y + 18.0}
        txt_clbl["txt"]["m_FontID"] = 590283773
        txt_clbl["txt"]["m_Align"] = 0
        txt_clbl["txt"]["m_LocaliseToken"] = ""
        txt_clbl["txt"]["m_string"] = ""
        txt_clbl["nds"]["m_NDSID"]["m_DataParentID"] = 0
        txt_clbl["nds"]["m_NDSID"]["m_FieldID"] = 0

        _, _, txt_cdsc = alloc(TYPE_TXT, "1326", fixed_key=KEY_TXT_CFG_DESC_0 + i)
        txt_cdsc["general"]["m_Name"] = f"TXT_ModCfgDesc_{i}"
        txt_cdsc["general"]["m_ParentID"] = id_mc
        txt_cdsc["general"]["m_Layer"] = 12
        txt_cdsc["general"]["m_Rect"] = {"h": 24.0, "w": 330.0, "x": 75.0, "y": row_y - 10.0}
        txt_cdsc["txt"]["m_FontID"] = 590283782
        txt_cdsc["txt"]["m_Align"] = 0
        txt_cdsc["txt"]["m_wrappable"] = False
        txt_cdsc["txt"]["m_LocaliseToken"] = ""
        txt_cdsc["txt"]["m_string"] = ""
        txt_cdsc["nds"]["m_NDSID"]["m_DataParentID"] = 0
        txt_cdsc["nds"]["m_NDSID"]["m_FieldID"] = 0

        _, _, btn_cprv = alloc(TYPE_BTN, "2398", fixed_key=KEY_BTN_CFG_PREV_0 + i)
        clean_arrow_btn(btn_cprv, f"BTN_ModCfgPrev_{i}", 290.0, row_y, scale=0.84)

        _, _, btn_cnxt = alloc(TYPE_BTN, "2397", fixed_key=KEY_BTN_CFG_NEXT_0 + i)
        clean_arrow_btn(btn_cnxt, f"BTN_ModCfgNext_{i}", 498.0, row_y, scale=0.84)

        _, _, tex_cbox = alloc(TYPE_TEX, "1325", fixed_key=KEY_TEX_CFG_BOX_0 + i)
        tex_cbox["general"]["m_Name"] = f"TEX_ModCfgBox_{i}"
        tex_cbox["general"]["m_ParentID"] = id_mc
        tex_cbox["general"]["m_Layer"] = 11
        tex_cbox["general"]["m_Rect"] = {"h": 36.0, "w": 160.0, "x": 394.0, "y": row_y}
        tex_cbox["nds"]["m_NDSID"]["m_DataParentID"] = 0
        tex_cbox["nds"]["m_NDSID"]["m_FieldID"] = 0

        _, _, txt_cval = alloc(TYPE_TXT, "391", fixed_key=KEY_TXT_CFG_VAL_0 + i)
        txt_cval["general"]["m_Name"] = f"TXT_ModCfgVal_{i}"
        txt_cval["general"]["m_ParentID"] = id_mc
        txt_cval["general"]["m_Layer"] = 12
        txt_cval["general"]["m_Rect"] = {"h": 34.0, "w": 152.0, "x": 394.0, "y": row_y + 10.0}
        txt_cval["txt"]["m_FontID"] = 590283773
        txt_cval["txt"]["m_Align"] = 1
        txt_cval["txt"]["m_shadow"] = True
        txt_cval["txt"]["m_LocaliseToken"] = ""
        txt_cval["txt"]["m_string"] = ""
        txt_cval["nds"]["m_NDSID"]["m_DataParentID"] = 0
        txt_cval["nds"]["m_NDSID"]["m_FieldID"] = 0

    # Bottom Action Bar: Uniform 0.85x0.85 scale (ZERO aspect-ratio stretching!)
    k_mtog, id_mtog, btn_mtog = alloc(TYPE_BTN, "2367", fixed_key=KEY_BTN_MOD_TOGGLE)
    btn_mtog["general"]["m_Name"] = "BTN_ModToggle"
    btn_mtog["general"]["m_ParentID"] = id_mc
    btn_mtog["general"]["m_Layer"] = 12
    btn_mtog["general"]["m_Rect"] = {"h": 66.0, "w": 194.0, "x": 116.0, "y": -222.0}
    btn_mtog["button"]["m_FontID"] = 590283773
    btn_mtog["button"]["m_LocaliseTitleToken"] = ""
    btn_mtog["button"]["m_Title"] = "ALWAYS ACTIVE"
    btn_mtog["button"]["m_TitleWidth"] = 176.0
    btn_mtog["focus"]["m_FocusLinkUpID"] = 0
    strip_credits_click(btn_mtog)
    scale_button_events(btn_mtog, 0.85, 0.85)

    k_mcfg, id_mcfg, btn_mcfg = alloc(TYPE_BTN, "2367", fixed_key=KEY_BTN_MOD_CONFIG)
    btn_mcfg["general"]["m_Name"] = "BTN_ModConfig"
    btn_mcfg["general"]["m_ParentID"] = id_mc
    btn_mcfg["general"]["m_Layer"] = 12
    btn_mcfg["general"]["m_Rect"] = {"h": 66.0, "w": 194.0, "x": 344.0, "y": -222.0}
    btn_mcfg["button"]["m_FontID"] = 590283773
    btn_mcfg["button"]["m_LocaliseTitleToken"] = ""
    btn_mcfg["button"]["m_Title"] = "SETTINGS"
    btn_mcfg["button"]["m_TitleWidth"] = 176.0
    btn_mcfg["focus"]["m_FocusLinkUpID"] = 0
    strip_credits_click(btn_mcfg)
    scale_button_events(btn_mcfg, 0.85, 0.85)

    # =========================================================================
    # 4. Native "Language" DropDown Row Inside PC Settings (MNU_[pc]_Settings)
    # =========================================================================
    SETTINGS_PC_PARENT = lst["2324"]["general"]["m_ParentID"]
    k_lrow, id_lrow, mnu_lang = alloc(TYPE_MNU, "2324")
    k_lbg, id_lbg, ply_lbg = alloc(TYPE_PLY, "2325")
    k_llbl, id_llbl, txt_llbl = alloc(TYPE_TXT, "2326", fixed_key=KEY_TXT_LANG_LABEL)

    k_cur, id_cur, dd_cur = alloc(TYPE_MNU, "2327")
    k_cbg, id_cbg, ply_cbg = alloc(TYPE_PLY, "2328")
    k_ctxt, id_ctxt, txt_cval = alloc(TYPE_TXT, "2329")
    k_carr, id_carr, tex_carr = alloc(TYPE_TEX, "2330")

    k_row, id_row, dd_row = alloc(TYPE_MNU, "2331")
    k_rbg, id_rbg, ply_rbg = alloc(TYPE_PLY, "2332")
    k_rtxt, id_rtxt, txt_rval = alloc(TYPE_TXT, "2333")

    k_dd, id_dd, dd_lang = alloc(TYPE_DD, "2334")
    k_foc, id_foc, dd_foc = alloc(TYPE_TEX, "2336")
    k_focc, id_focc, dd_focc = alloc(TYPE_TEX, "2337")

    k_lwm, id_lwm, mnu_lwarn = alloc(TYPE_MNU, "2324")
    k_lwt, id_lwt, txt_lwarn = alloc(TYPE_TXT, "2326", fixed_key=KEY_TXT_LANG_WARN)

    mnu_lang["general"]["m_Name"] = "MNU_LanguageSetting"
    mnu_lang["general"]["m_ParentID"] = SETTINGS_PC_PARENT
    mnu_lang["general"]["m_Rect"] = {"h": 45.0, "w": 534.0, "x": 286.0, "y": -103.0}
    mnu_lang["general"]["m_FinalPos"] = {"x": 487.0, "y": -90.0}
    mnu_lang["mnu"]["m_ActivatorID"] = 0

    ply_lbg["general"]["m_Name"] = "PLY_LangBacker"
    ply_lbg["general"]["m_ParentID"] = id_lrow

    txt_llbl["general"]["m_Name"] = "TXT_LanguageLabel"
    txt_llbl["general"]["m_ParentID"] = id_lrow
    txt_llbl["txt"]["m_LocaliseToken"] = ""
    txt_llbl["txt"]["m_string"] = "Language"

    dd_cur["general"]["m_Name"] = "DD_LangCurrent"
    dd_cur["general"]["m_ParentID"] = id_lrow
    dd_cur["nds"]["m_NDSID"]["m_DataParentID"] = id_dd
    dd_cur["nds"]["m_NDSID"]["m_FieldID"] = NDS_LANG_ITEM_ID

    ply_cbg["general"]["m_Name"] = "PLY_LangCurBacker"
    ply_cbg["general"]["m_ParentID"] = id_cur

    txt_cval["general"]["m_Name"] = "TXT_LangCurVal"
    txt_cval["general"]["m_ParentID"] = id_cur
    txt_cval["nds"]["m_NDSID"]["m_DataParentID"] = id_cur
    txt_cval["nds"]["m_NDSID"]["m_FieldID"] = NDS_LANG_ITEM_ID

    tex_carr["general"]["m_Name"] = "TEX_LangDownArrow"
    tex_carr["general"]["m_ParentID"] = id_cur

    dd_row["general"]["m_Name"] = "DD_LangRow"
    dd_row["general"]["m_ParentID"] = id_lrow
    dd_row["nds"]["m_NDSID"]["m_DataParentID"] = id_dd
    dd_row["nds"]["m_NDSID"]["m_FieldID"] = NDS_LANG_ITEM_ID

    ply_rbg["general"]["m_Name"] = "PLY_LangRowBacker"
    ply_rbg["general"]["m_ParentID"] = id_row

    txt_rval["general"]["m_Name"] = "TXT_LangRowVal"
    txt_rval["general"]["m_ParentID"] = id_row
    txt_rval["nds"]["m_NDSID"]["m_DataParentID"] = id_row
    txt_rval["nds"]["m_NDSID"]["m_FieldID"] = NDS_LANG_ITEM_ID

    dd_foc["general"]["m_Name"] = "DD_LangFocus"
    dd_foc["general"]["m_ParentID"] = id_lrow

    dd_focc["general"]["m_Name"] = "DD_LangFocusCurrent"
    dd_focc["general"]["m_ParentID"] = id_lrow

    dd_lang["general"]["m_Name"] = "DD_Language"
    dd_lang["general"]["m_ParentID"] = id_lrow
    dd_lang["general"]["m_Rect"] = {"h": 225.0, "w": 220.0, "x": 157.0, "y": -90.0}
    dd_lang["DropDown"]["m_CurrentTemplateID"] = id_cur
    dd_lang["DropDown"]["m_CurrentFocusTemplateID"] = id_focc
    dd_lang["List"]["m_TemplateID"] = id_row
    dd_lang["List"]["m_FocusTemplateID"] = id_foc
    dd_lang["List"]["m_NDSLocalFieldID"] = NDS_LANG_ITEM_ID
    dd_lang["nds"]["m_NDSID"]["m_FieldID"] = NDS_LANG_LIST_ID

    mnu_lwarn["general"]["m_Name"] = "MNU_LanguageWarning"
    mnu_lwarn["general"]["m_ParentID"] = SETTINGS_PC_PARENT
    mnu_lwarn["general"]["m_Layer"] = 10
    mnu_lwarn["general"]["m_Rect"] = {"h": 40.0, "w": 534.0, "x": 286.0, "y": -228.0}
    mnu_lwarn["general"]["m_FinalPos"] = {"x": 487.0, "y": -215.0}
    mnu_lwarn["mnu"]["m_ActivatorID"] = 0

    txt_lwarn["general"]["m_Name"] = "TXT_LanguageWarning"
    txt_lwarn["general"]["m_ParentID"] = id_lwm
    txt_lwarn["general"]["m_Layer"] = 10
    txt_lwarn["general"]["m_Rect"] = {"h": 40.0, "w": 520.0, "x": 0.0, "y": 10.0}
    txt_lwarn["general"]["m_FinalPos"] = {"x": 487.0, "y": -205.0}
    txt_lwarn["txt"]["m_FontID"] = 590283782
    txt_lwarn["txt"]["m_Align"] = 1
    txt_lwarn["txt"]["m_shadow"] = True
    txt_lwarn["txt"]["m_wrappable"] = False
    txt_lwarn["txt"]["m_LocaliseToken"] = ""
    txt_lwarn["txt"]["m_string"] = ""

    from patch_scheme_ui import patch_scheme_editor
    patch_scheme_editor(lst, added_nodes, used_keys, scene_label=OUT_BKM.name)

    # =========================================================================
    # 6. Clone Native Online Safe Mode Popup (OK + CANCEL + Worm) from WMD_LocalLobby.bkm MNU_QuitDialog
    # =========================================================================
    ll_path = Path("/home/mtdev/ProjectWMD/re/extracted/WMD_LocalLobby.bkm")
    if ll_path.exists():
        ll_raw = ll_path.read_text("utf-8", errors="replace")
        ll_lst = json.loads(re.sub(r'(\d+)\.(?=[,\s\]}])', r'\1.0', ll_raw))["scene"]["list"]
        popup_specs = [
            ("893", TYPE_MNU, 6990, "MNU_OnlineWarnDialog"),
            ("912", TYPE_TEX, 6991, "TEX_OnlineWarnPanel"),
            ("924", TYPE_TXT, 6992, "TXT_OnlineWarnTitle"),
            ("942", TYPE_BTN, 6993, "BTN_OnlineWarnOK"),
            ("959", TYPE_TXT, 6994, "TXT_OnlineWarnBody"),
            ("982", TYPE_TEX, 6995, "TEX_OnlineWarnBacker"),
            ("851", 0x1B6B,   6996, "XOM_OnlineWarnWorm"),
            ("994", TYPE_PLY, 6997, "PLY_OnlineWarnFade"),
            ("808", TYPE_BTN, 6998, "BTN_OnlineWarnCancel"),
        ]
        id_remap = {ll_lst[src_k]["general"]["m_id"]: make_id(ttag, fkey) for src_k, ttag, fkey, _ in popup_specs}
        for src_k, ttag, fkey, new_name in popup_specs:
            node = copy.deepcopy(ll_lst[src_k])
            old_id = node["general"]["m_id"]
            old_pid = node["general"]["m_ParentID"]
            new_id = id_remap[old_id]
            node["general"]["m_id"] = new_id
            node["general"]["m_Name"] = new_name
            # Parent dialog root to MNU_Master (0x1B5A0002), matching WMD_FrontEnd native dialogs
            node["general"]["m_ParentID"] = id_remap.get(old_pid, 0x1B5A0002)
            # Clear localization tokens / NDS bindings so our custom text always displays verbatim
            if "nds" in node:
                node["nds"]["m_NDSID"] = {"m_FieldID": 0, "m_TableID": 0}
            node["flags"]["m_bParentActive"] = True
            if new_name == "MNU_OnlineWarnDialog":
                node["general"]["m_Layer"] = 10
                node["flags"]["m_bActive"] = True
                node["flags"]["m_bInvisible"] = False
                node["flags"]["m_bClickable"] = False
                node["flags"]["m_bFocusable"] = False
                if "focus" in node:
                    node["focus"]["m_FocusOrder"] = -1
                if "mnu" in node:
                    node["mnu"]["m_ActivatorID"] = 0
                if "m_pEventSystem" in node:
                    node["m_pEventSystem"]["list"] = {}
            elif new_name == "TEX_OnlineWarnPanel":
                node["general"]["m_Layer"] = 18
                node["flags"]["m_bActive"] = True
                node["flags"]["m_bInvisible"] = False
                node["flags"]["m_bClickable"] = False
            elif new_name == "PLY_OnlineWarnFade":
                node["general"]["m_Layer"] = 17
                node["flags"]["m_bActive"] = True
                node["flags"]["m_bInvisible"] = False
                node["flags"]["m_bClickable"] = False
            elif new_name == "TEX_OnlineWarnBacker":
                node["general"]["m_Layer"] = 19
                node["flags"]["m_bActive"] = True
                node["flags"]["m_bInvisible"] = False
                node["flags"]["m_bClickable"] = False
            elif new_name == "TXT_OnlineWarnTitle":
                node["general"]["m_Layer"] = 19
                node["flags"]["m_bActive"] = True
                node["flags"]["m_bInvisible"] = False
                node["txt"]["m_LocaliseToken"] = ""
                node["txt"]["m_string"] = "ONLINE MULTIPLAYER"
            elif new_name == "TXT_OnlineWarnBody":
                node["general"]["m_Layer"] = 20
                node["flags"]["m_bActive"] = True
                node["flags"]["m_bInvisible"] = False
                node["txt"]["m_LocaliseToken"] = ""
                node["txt"]["m_string"] = "ProjectWMD does not support gameplay mods in online matches yet. Gameplay mods will be disabled for this session while visual mods remain active."
            elif new_name in ("BTN_OnlineWarnOK", "BTN_OnlineWarnCancel"):
                node["general"]["m_Layer"] = 19
                node["flags"]["m_bActive"] = True
                node["flags"]["m_bInvisible"] = False
                node["flags"]["m_bAlwaysFocusable"] = False
                node["button"]["m_LocaliseTitleToken"] = ""
                node["button"]["m_Title"] = "OK" if new_name == "BTN_OnlineWarnOK" else "CANCEL"
                # Keep hover scale animations (7,8) only; strip click/action events so C++ handles OK/CANCEL
                ev_list = node.get("m_pEventSystem", {}).get("list", {})
                node.setdefault("m_pEventSystem", {})["list"] = {ek: ev_list[ek] for ek in ("7", "8") if ek in ev_list}
            elif new_name == "XOM_OnlineWarnWorm":
                node["general"]["m_Layer"] = 20
                node["flags"]["m_bActive"] = True
                node["flags"]["m_bInvisible"] = False
            added_nodes[str(fkey)] = node
            used_keys.add(fkey)

        # Strip event[30] (RFlow online transition) from the 4 visible online buttons
        # and create 4 real OK buttons at the exact BTN_OnlineWarnOK slot, each carrying
        # one native event[30] (Host=2, 1vs1=9, Quick=11, Browse=3). When the popup opens,
        # C++ activates only the matching OK button so the engine natively fires event[30] on click!
        ok_template = added_nodes["6993"]
        online_proxies = [
            ("180", 7000, "BTN_OnlineWarnOK_Host"),
            ("192", 7001, "BTN_OnlineWarnOK_1vs1"),
            ("51",  7002, "BTN_OnlineWarnOK_Quick"),
            ("174", 7003, "BTN_OnlineWarnOK_Browse"),
        ]
        for src_btn_k, pkey, pname in online_proxies:
            orig_btn = lst[src_btn_k]
            ev_map = orig_btn.get("m_pEventSystem", {}).get("list", {})
            ev30 = ev_map.pop("30", None)
            pnode = copy.deepcopy(ok_template)
            pnode["general"]["m_id"] = make_id(TYPE_BTN, pkey)
            pnode["general"]["m_Name"] = pname
            pnode["button"]["m_LocaliseTitleToken"] = ""
            pnode["button"]["m_Title"] = "OK"
            ev_p = pnode.setdefault("m_pEventSystem", {}).setdefault("list", {})
            if ev30:
                ev_p["30"] = ev30
            added_nodes[str(pkey)] = pnode
            used_keys.add(pkey)

        # Hide the template BTN_OnlineWarnOK (6993) off-screen; we use it only as anchor to find MNU_OnlineWarnDialog
        ok_template["general"]["m_Rect"] = {"x": 99999.0, "y": 99999.0, "w": 1.0, "h": 1.0}
        ok_template["general"]["m_FinalPos"] = {"x": 99999.0, "y": 99999.0}
        ok_template["flags"]["m_bClickable"] = False
        ok_template["flags"]["m_bFocusable"] = False

        print("  Cloned MNU_OnlineWarnDialog (9 nodes + 4 native OK action buttons) -> key=6990 0x1B5A1B4E")

        # =====================================================================
        # 7. Clone Native Update Available Popup (DOWNLOAD + LATER + Worm)
        # =====================================================================
        upd_specs = [
            ("893", TYPE_MNU, 7010, "MNU_UpdateDialog"),
            ("912", TYPE_TEX, 7011, "TEX_UpdatePanel"),
            ("924", TYPE_TXT, 7012, "TXT_UpdateTitle"),
            ("942", TYPE_BTN, 7013, "BTN_UpdateOpen"),
            ("959", TYPE_TXT, 7014, "TXT_UpdateBody"),
            ("982", TYPE_TEX, 7015, "TEX_UpdateBacker"),
            ("851", 0x1B6B,   7016, "XOM_UpdateWorm"),
            ("994", TYPE_PLY, 7017, "PLY_UpdateFade"),
            ("808", TYPE_BTN, 7018, "BTN_UpdateLater"),
        ]
        upd_remap = {ll_lst[src_k]["general"]["m_id"]: make_id(ttag, fkey) for src_k, ttag, fkey, _ in upd_specs}
        for src_k, ttag, fkey, new_name in upd_specs:
            node = copy.deepcopy(ll_lst[src_k])
            old_id = node["general"]["m_id"]
            old_pid = node["general"]["m_ParentID"]
            node["general"]["m_id"] = upd_remap[old_id]
            node["general"]["m_Name"] = new_name
            node["general"]["m_ParentID"] = upd_remap.get(old_pid, 0x1B5A0002)
            if "nds" in node:
                node["nds"]["m_NDSID"] = {"m_FieldID": 0, "m_TableID": 0}
            node["flags"]["m_bParentActive"] = True
            if new_name == "MNU_UpdateDialog":
                node["general"]["m_Layer"] = 10
                node["flags"]["m_bActive"] = True
                node["flags"]["m_bInvisible"] = False
                node["flags"]["m_bClickable"] = False
                node["flags"]["m_bFocusable"] = False
                if "focus" in node:
                    node["focus"]["m_FocusOrder"] = -1
                if "mnu" in node:
                    node["mnu"]["m_ActivatorID"] = 0
                if "m_pEventSystem" in node:
                    node["m_pEventSystem"]["list"] = {}
            elif new_name == "TEX_UpdatePanel":
                node["general"]["m_Layer"] = 18
                node["flags"]["m_bActive"] = True
                node["flags"]["m_bInvisible"] = False
                node["flags"]["m_bClickable"] = False
            elif new_name == "PLY_UpdateFade":
                node["general"]["m_Layer"] = 17
                node["flags"]["m_bActive"] = True
                node["flags"]["m_bInvisible"] = False
                node["flags"]["m_bClickable"] = False
            elif new_name == "TEX_UpdateBacker":
                node["general"]["m_Layer"] = 19
                node["flags"]["m_bActive"] = True
                node["flags"]["m_bInvisible"] = False
                node["flags"]["m_bClickable"] = False
            elif new_name == "TXT_UpdateTitle":
                node["general"]["m_Layer"] = 19
                node["flags"]["m_bActive"] = True
                node["flags"]["m_bInvisible"] = False
                node["txt"]["m_LocaliseToken"] = ""
                node["txt"]["m_string"] = "UPDATE AVAILABLE"
            elif new_name == "TXT_UpdateBody":
                node["general"]["m_Layer"] = 20
                node["flags"]["m_bActive"] = True
                node["flags"]["m_bInvisible"] = False
                node["txt"]["m_LocaliseToken"] = ""
                node["txt"]["m_string"] = "A new version of ProjectWMD is available. Click DOWNLOAD to open GitHub Releases."
            elif new_name in ("BTN_UpdateOpen", "BTN_UpdateLater"):
                node["general"]["m_Layer"] = 19
                node["flags"]["m_bActive"] = True
                node["flags"]["m_bInvisible"] = False
                node["flags"]["m_bAlwaysFocusable"] = False
                node["button"]["m_LocaliseTitleToken"] = ""
                node["button"]["m_Title"] = "DOWNLOAD" if new_name == "BTN_UpdateOpen" else "LATER"
                ev_list = node.get("m_pEventSystem", {}).get("list", {})
                node.setdefault("m_pEventSystem", {})["list"] = {ek: ev_list[ek] for ek in ("7", "8") if ek in ev_list}
            elif new_name == "XOM_UpdateWorm":
                node["general"]["m_Layer"] = 20
                node["flags"]["m_bActive"] = True
                node["flags"]["m_bInvisible"] = False
            added_nodes[str(fkey)] = node
            used_keys.add(fkey)
        print("  Cloned MNU_UpdateDialog (9 nodes w/ DOWNLOAD+LATER+Worm) -> key=7010 0x1B5A1B62")

    # Commit all allocated nodes & verify zero orphaned parents
    lst.update(added_nodes)
    all_mids = {v["general"]["m_id"] for v in lst.values()}
    for k, node in added_nodes.items():
        pid = node["general"]["m_ParentID"]
        assert pid in all_mids, f"Orphaned parent 0x{pid:08X} on key {k} ({node['general']['m_Name']})"

    loop_max = max(int(k) for k in lst.keys()) + 1
    data["scene"]["loopMax"] = loop_max

    OUT_BKM.parent.mkdir(parents=True, exist_ok=True)
    # Minified JSON cuts WMD_FrontEnd.bkm from ~18.2 MB -> ~7.9 MB (-56.5%) for faster boot parsing!
    OUT_BKM.write_text(json.dumps(data, separators=(",", ":")), encoding="utf-8")
    print(f"SUCCESS! Wrote {OUT_BKM} ({OUT_BKM.stat().st_size:,} bytes, minified)")
    print(f"  Added nodes:  {len(added_nodes)} (0 orphans)")
    print(f"  LT_Mods:      key={k_mlst} 0x{id_mlst:08X} (NDS list/row/detail/icon = 0x{NDS_MODS_LIST_ID:08X}..D7)")
    print(f"  loopMax:      {loop_max}")


if __name__ == "__main__":
    main()
