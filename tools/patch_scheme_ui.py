#!/usr/bin/env python3
"""
ProjectWMD — Native Scheme Editor Extended Options & Conditional Scrollbar Patcher
Shared helper invoked by both:
  - tools/patch_lobby_modes.py   (WMD_LocalLobby.bkm, WMD_LocalMidRoundLobby.bkm)
  - tools/patch_frontend_mods.py (WMD_FrontEnd.bkm)

Injects:
  1. 4 native cIP2_2DDropDown rows at the bottom of MNU_GameSettings (Game tab):
       - Bouncing Worms   (NDS 0x2EE202DA / 0x2EE202DB)
       - Custom Gravity   (NDS 0x2EE202DC / 0x2EE202DD)
       - Wind Multiplier  (NDS 0x2EE202DE / 0x2EE202DF)
       - Damage Scale     (NDS 0x2EE202E0 / 0x2EE202E1)
  2. Conditional native Scrollbar widgets (Track + Thumb + Up/Down) on ALL 6 static
     Scheme category panels (Time, Game, Objects, Crates, Crafting, Forts).
     Panels with <= 10 rows auto-hide the scrollbar at runtime; panels with > 10 rows
     (Game = 14 rows) automatically show the scrollbar and enable wheel + button scroll.
"""
import copy

TYPE_MNU = 0x1B5A
TYPE_PLY = 0x1B5B
TYPE_TEX = 0x1B5C
TYPE_TXT = 0x1B5D
TYPE_BTN = 0x1B66
TYPE_DD  = 0x1B6A

# Fixed BKM keys for the 4 Extended Scheme rows inside MNU_GameSettings (same across all scenes)
KEY_MNU_EXT_BOUNCE = 7100  # 0x1B5A1BBC
KEY_MNU_EXT_GRAV   = 7101  # 0x1B5A1BBD
KEY_MNU_EXT_WIND   = 7102  # 0x1B5A1BBE
KEY_MNU_EXT_DMG    = 7103  # 0x1B5A1BBF
KEY_MNU_EXT_WALK   = 7109  # 0x1B5A1BC5

KEY_TXT_EXT_BOUNCE = 7104  # 0x1B5D1BC0
KEY_TXT_EXT_GRAV   = 7105  # 0x1B5D1BC1
KEY_TXT_EXT_WIND   = 7106  # 0x1B5D1BC2
KEY_TXT_EXT_DMG    = 7107  # 0x1B5D1BC3
KEY_TXT_EXT_WALK   = 7108  # 0x1B5D1BC4 (contiguous with 7104..7107)

# Conditional Scrollbar keys for all 6 static Scheme panels (4 widgets each: TRK, THM, UP, DN)
# Game (7110..7113), Time (7114..7117), Objects (7118..7121),
# Crates (7122..7125), Crafting (7126..7129), Forts (7130..7133)
SCHEME_PANELS = [
    ("MNU_GameSettings",     7110),
    ("MNU_TimeSettings",     7114),
    ("MNU_ObjectsSettings",  7118),
    ("MNU_CratesSettings",   7122),
    ("MNU_CraftingSettings", 7126),
    ("MNU_FortsSettings",    7130),
]

EXT_SCHEME_ROWS = [
    ("MNU_ExtScheme_Bounce", "TXT_ExtScheme_Bounce", "Bouncing Worms",  KEY_MNU_EXT_BOUNCE, KEY_TXT_EXT_BOUNCE, 0x2EE202DA, 0x2EE202DB),
    ("MNU_ExtScheme_Grav",   "TXT_ExtScheme_Grav",   "Custom Gravity",  KEY_MNU_EXT_GRAV,   KEY_TXT_EXT_GRAV,   0x2EE202DC, 0x2EE202DD),
    ("MNU_ExtScheme_Wind",   "TXT_ExtScheme_Wind",   "Wind Multiplier", KEY_MNU_EXT_WIND,   KEY_TXT_EXT_WIND,   0x2EE202DE, 0x2EE202DF),
    ("MNU_ExtScheme_Dmg",    "TXT_ExtScheme_Dmg",    "Damage Scale",    KEY_MNU_EXT_DMG,    KEY_TXT_EXT_DMG,    0x2EE202E0, 0x2EE202E1),
    ("MNU_ExtScheme_Walk",   "TXT_ExtScheme_Walk",   "Worm Walk Speed", KEY_MNU_EXT_WALK,   KEY_TXT_EXT_WALK,   0x2EE202E2, 0x2EE202E3),
]

MAX_VISIBLE_ROWS = 10


def _find_node_by_name(lst: dict, name: str):
    for k, n in lst.items():
        if n["general"]["m_Name"] == name:
            return k, n
    return None, None


def _find_tex_and_btn_templates(lst: dict, added_nodes: dict):
    """Find a clean cIP2_2DTex template and a clean cIP2_2DButton arrow template in the current BKM."""
    all_nodes = list(lst.items()) + list(added_nodes.items())
    tex_tpl_key = None
    btn_tpl_key = None

    for k, n in all_nodes:
        mid = n["general"]["m_id"]
        ttag = (mid >> 16) & 0xFFFF
        nm = n["general"]["m_Name"]
        if tex_tpl_key is None and ttag == TYPE_TEX and ("Focus" in nm or "ScrollTrack" in nm):
            tex_tpl_key = k
        if btn_tpl_key is None and ttag == TYPE_BTN and ("AudioArrow" in nm or "ScrollUp" in nm or "Arrow" in nm):
            btn_tpl_key = k

    if tex_tpl_key is None:
        for k, n in all_nodes:
            if ((n["general"]["m_id"] >> 16) & 0xFFFF) == TYPE_TEX:
                tex_tpl_key = k
                break
    if btn_tpl_key is None:
        for k, n in all_nodes:
            if ((n["general"]["m_id"] >> 16) & 0xFFFF) == TYPE_BTN:
                btn_tpl_key = k
                break
    return tex_tpl_key, btn_tpl_key


def _tighten_scheme_row(all_nodes_list, row_mid: int, row_node: dict):
    """Tighten a 645px Scheme row to 612px shifted left (-16px) to leave a 28px right gutter for the scrollbar."""
    row_node["general"]["m_Rect"]["x"] = -16.0
    row_node["general"]["m_Rect"]["w"] = 612.0
    if "m_FinalPos" in row_node["general"]:
        row_node["general"]["m_FinalPos"]["x"] = -16.0
    for child in all_nodes_list:
        if child["general"]["m_ParentID"] != row_mid:
            continue
        r = child["general"].get("m_Rect")
        if not r:
            continue
        cname = child["general"]["m_Name"]
        if cname.startswith("PLY_"):
            r["w"] = 612.0
        elif cname.startswith("TXT_"):
            r["x"] = -166.0
            r["w"] = 260.0
        elif cname.startswith("DD_"):
            r["x"] = 218.0


def _clone_game_setting_row(lst: dict, added_nodes: dict, used_keys: set,
                            template_row_mid: int, game_panel_mid: int,
                            row_name: str, txt_name: str, label: str,
                            row_key: int, txt_key: int,
                            nds_list_id: int, nds_item_id: int,
                            initial_y: float):
    """Deep-clone MNU_GameSetting_01 and all its descendants (DD_Current, DD_Row, DD_Setting, Focus) with fresh IDs."""
    next_k = max(max(used_keys) + 1, 7200)

    def alloc_key(fixed_k=None):
        nonlocal next_k
        if fixed_k is not None:
            assert fixed_k not in used_keys, f"Duplicate scheme BKM key {fixed_k}"
            used_keys.add(fixed_k)
            return fixed_k
        while next_k in used_keys:
            next_k += 1
        k = next_k
        next_k += 1
        used_keys.add(k)
        return k

    # Collect full subtree rooted at template_row_mid
    by_id = {n["general"]["m_id"]: n for n in lst.values()}
    subtree = []
    queue = [template_row_mid]
    while queue:
        cur = queue.pop(0)
        node = by_id.get(cur)
        if not node:
            continue
        subtree.append(node)
        for cand in lst.values():
            if cand["general"]["m_ParentID"] == cur:
                queue.append(cand["general"]["m_id"])

    # Allocate new IDs for every node in the subtree
    old_to_new_id = {}
    new_nodes = []
    dd_new_id = 0
    cur_new_id = 0
    itm_new_id = 0

    for node in subtree:
        old_id = node["general"]["m_id"]
        ttag = (old_id >> 16) & 0xFFFF
        nm = node["general"]["m_Name"]

        if old_id == template_row_mid:
            nk = alloc_key(row_key)
        elif node["general"]["m_ParentID"] == template_row_mid and nm.startswith("TXT_"):
            nk = alloc_key(txt_key)
        else:
            nk = alloc_key(None)

        new_id = (ttag << 16) | nk
        old_to_new_id[old_id] = new_id
        clone = copy.deepcopy(node)
        clone["general"]["m_id"] = new_id
        new_nodes.append((str(nk), old_id, clone))

        if ttag == TYPE_DD:
            dd_new_id = new_id
        elif node["general"]["m_ParentID"] == template_row_mid and "Current" in nm and ttag == TYPE_MNU:
            cur_new_id = new_id
        elif node["general"]["m_ParentID"] == template_row_mid and "Row" in nm and ttag == TYPE_MNU:
            itm_new_id = new_id

    # Remap parent IDs, dropdown template references, and NDS field IDs
    for k_str, old_id, clone in new_nodes:
        g = clone["general"]
        old_parent = g["m_ParentID"]
        if old_id == template_row_mid:
            g["m_Name"] = row_name
            g["m_ParentID"] = game_panel_mid
            g["m_Rect"]["y"] = initial_y
            if "m_FinalPos" in g:
                g["m_FinalPos"]["y"] = initial_y
            if "mnu" in clone:
                clone["mnu"]["m_ActivatorID"] = 0
        else:
            g["m_ParentID"] = old_to_new_id.get(old_parent, old_parent)

        # Label text
        if g["m_id"] == ((TYPE_TXT << 16) | txt_key):
            g["m_Name"] = txt_name
            if "txt" in clone:
                clone["txt"]["m_LocaliseToken"] = ""
                clone["txt"]["m_string"] = label

        # Dropdown widget references
        if "DropDown" in clone:
            dd = clone["DropDown"]
            for field in ("m_CurrentTemplateID", "m_CurrentFocusTemplateID"):
                if field in dd and dd[field] in old_to_new_id:
                    dd[field] = old_to_new_id[dd[field]]
        if "List" in clone:
            ls = clone["List"]
            for field in ("m_TemplateID", "m_FocusTemplateID"):
                if field in ls and ls[field] in old_to_new_id:
                    ls[field] = old_to_new_id[ls[field]]
            ls["m_NDSLocalFieldID"] = nds_item_id

        # NDS bindings
        if "nds" in clone and "m_NDSID" in clone["nds"]:
            nds = clone["nds"]["m_NDSID"]
            ttag = (g["m_id"] >> 16) & 0xFFFF
            if ttag == TYPE_DD:
                nds["m_FieldID"] = nds_list_id
                nds["m_DataParentID"] = 0
                nds["m_DirtyActionGroup"] = 88
                clone["nds"]["m_bNDSMustPrime"] = True
            elif g["m_id"] == cur_new_id or g["m_id"] == itm_new_id:
                nds["m_DataParentID"] = dd_new_id
                nds["m_FieldID"] = nds_item_id
                nds["m_DirtyActionGroup"] = 88
            elif old_parent in old_to_new_id and (old_to_new_id[old_parent] in (cur_new_id, itm_new_id)):
                if ttag == TYPE_TXT:
                    nds["m_DataParentID"] = old_to_new_id[old_parent]
                    nds["m_FieldID"] = nds_item_id
                    nds["m_DirtyActionGroup"] = 88

        added_nodes[k_str] = clone

    return (TYPE_MNU << 16) | row_key, added_nodes[str(row_key)]


def patch_scheme_editor(lst: dict, added_nodes: dict, used_keys: set, scene_label: str = ""):
    """Patch all 6 static Scheme panels with conditional scrollbars and add 4 Extended Scheme rows to Game."""
    _, game_panel = _find_node_by_name(lst, "MNU_GameSettings")
    if not game_panel:
        return

    game_panel_mid = game_panel["general"]["m_id"]
    vanilla_game_rows = [
        n for n in lst.values()
        if n["general"]["m_ParentID"] == game_panel_mid and n["general"]["m_Name"].startswith("MNU_")
    ]
    vanilla_game_rows.sort(key=lambda n: -n["general"]["m_Rect"]["y"])
    if not vanilla_game_rows:
        return

    template_row_mid = vanilla_game_rows[0]["general"]["m_id"]

    # 1. Clone 4 Extended Scheme rows into MNU_GameSettings (parked cleanly inside slot 9 at y=-249
    #    so they never poke out below the panel on frame 1 before C++ virtual scrolling takes over)
    new_game_rows = []
    for idx, (rname, tname, lbl, rkey, tkey, nds_list, nds_item) in enumerate(EXT_SCHEME_ROWS):
        rmid, rnode = _clone_game_setting_row(
            lst, added_nodes, used_keys,
            template_row_mid, game_panel_mid,
            rname, tname, lbl, rkey, tkey, nds_list, nds_item,
            initial_y=-249.0,
        )
        new_game_rows.append((rmid, rnode))

    # 2. Tighten all 14 rows in MNU_GameSettings for the right-hand scrollbar gutter
    all_nodes_list = list(lst.values()) + list(added_nodes.values())
    for rnode in vanilla_game_rows:
        _tighten_scheme_row(all_nodes_list, rnode["general"]["m_id"], rnode)
    for rmid, rnode in new_game_rows:
        _tighten_scheme_row(all_nodes_list, rmid, rnode)

    # 3. Inject conditional Scrollbar widgets (Track + Thumb + Up/Down) into ALL 6 static Scheme panels
    tex_tpl_key, btn_tpl_key = _find_tex_and_btn_templates(lst, added_nodes)
    src_map = {**lst, **added_nodes}
    if not tex_tpl_key or not btn_tpl_key:
        return

    injected_panels = 0
    for pname, base_key in SCHEME_PANELS:
        _, panel = _find_node_by_name(lst, pname)
        if not panel:
            continue
        pmid = panel["general"]["m_id"]

        k_trk, k_thm, k_up, k_dn = base_key, base_key + 1, base_key + 2, base_key + 3
        for k in (k_trk, k_thm, k_up, k_dn):
            assert k not in used_keys, f"Duplicate scheme scrollbar key {k}"
            used_keys.add(k)

        for k, nm, x, y, w, h, layer in [
            (k_trk, f"TEX_SchScrTrk_{pname}", 314.0, -24.0, 8.0, 416.0, 11),
            (k_thm, f"TEX_SchScrThm_{pname}", 314.0,  40.0, 8.0, 297.0, 12),
        ]:
            node = copy.deepcopy(src_map[tex_tpl_key])
            node["general"]["m_id"] = (TYPE_TEX << 16) | k
            node["general"]["m_Name"] = nm
            node["general"]["m_ParentID"] = pmid
            node["general"]["m_Layer"] = layer
            node["general"]["m_Rect"] = {"x": x, "y": y, "w": w, "h": h}
            if "m_FinalPos" in node["general"]:
                node["general"]["m_FinalPos"]["x"] = x
                node["general"]["m_FinalPos"]["y"] = y
            if "flags" in node:
                node["flags"]["m_bActive"] = True
                node["flags"]["m_bInvisible"] = False
            if "nds" in node and "m_NDSID" in node["nds"]:
                node["nds"]["m_NDSID"]["m_DataParentID"] = 0
                node["nds"]["m_NDSID"]["m_FieldID"] = 0
            added_nodes[str(k)] = node

        for k, nm, y, angle in [
            (k_up, f"BTN_SchScrUp_{pname}",  209.0,  90.0),
            (k_dn, f"BTN_SchScrDn_{pname}", -257.0, 270.0),
        ]:
            node = copy.deepcopy(src_map[btn_tpl_key])
            node["general"]["m_id"] = (TYPE_BTN << 16) | k
            node["general"]["m_Name"] = nm
            node["general"]["m_ParentID"] = pmid
            node["general"]["m_Layer"] = 12
            node["general"]["m_Rect"] = {"x": 314.0, "y": y, "w": 33.0, "h": 36.0}
            node["general"]["m_Scale"] = {"x": 0.62, "y": 0.62, "z": 1.0}
            node["general"]["m_Angle"] = angle
            if "m_FinalPos" in node["general"]:
                node["general"]["m_FinalPos"]["x"] = 314.0
                node["general"]["m_FinalPos"]["y"] = y
            if "PCListFrame" in node:
                node["PCListFrame"]["m_bLockedState"] = False
                node["PCListFrame"]["m_LockedCallbackID"] = 0
            if "focus" in node:
                node["focus"]["m_FocusGroup"] = -1
                node["focus"]["m_FocusOrder"] = -1
                node["focus"]["m_FocusLinkUpID"] = 0
                node["focus"]["m_FocusLinkDownID"] = 0
                node["focus"]["m_FocusLinkLeftID"] = 0
                node["focus"]["m_FocusLinkRightID"] = 0
                node["focus"]["m_ModifiedLockGroup"] = 0
                node["focus"]["m_bFocusCasting"] = False
                node["focus"]["m_bFocusLinkLeftBlocked"] = False
                node["focus"]["m_bFocusLinkRightBlocked"] = False
                node["focus"]["m_bFocusLinkUpBlocked"] = False
                node["focus"]["m_bFocusLinkDownBlocked"] = False
            if "nds" in node:
                node["nds"]["m_bNDSMustPrime"] = False
                if "m_NDSID" in node["nds"]:
                    node["nds"]["m_NDSID"]["m_DataParentID"] = 0
                    node["nds"]["m_NDSID"]["m_FieldID"] = 0
                    node["nds"]["m_NDSID"]["m_DirtyActionGroup"] = -1
            node["m_pEventSystem"] = {"list": {}}
            if "flags" in node:
                node["flags"]["m_bActive"] = True
                node["flags"]["m_bInvisible"] = False
                node["flags"]["m_bClickable"] = True
                node["flags"]["m_bFocusable"] = True
            added_nodes[str(k)] = node

        injected_panels += 1

    print(f"  [SchemeUI] Patched {scene_label}: +4 Extended Scheme rows in MNU_GameSettings, conditional scrollbars on {injected_panels} panels")
