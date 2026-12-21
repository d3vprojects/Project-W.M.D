#!/usr/bin/env python3
"""
Decode Worms W.M.D AllText*.bin (string tables) and DataPC/FrontEnd.gui (79 UI screens),
cross-referencing text hashes against UI screens to locate the Main Menu and its buttons.
"""
import re
import struct
from pathlib import Path

GAME_DIR = Path("/mnt/HD2/SteamLibrary/steamapps/common/WormsWMD")
OUT_MD = Path("/home/mtdev/worms-wmd-modkit/docs/FRONTEND_MAP.md")


def load_alltext(path: Path) -> dict[int, str]:
    data = path.read_bytes()
    ver, fsize, count, entry_sz = struct.unpack_from("<IIII", data, 0)
    assert ver == 1 and entry_sz == 8, f"Unexpected header: {ver}, {entry_sz}"
    result = {}
    for i in range(count):
        h, off = struct.unpack_from("<II", data, 16 + i * 8)
        abs_off = off + 8
        end = data.find(b"\x00", abs_off)
        if end == -1:
            end = len(data)
        result[h] = data[abs_off:end].decode("utf-8", errors="replace")
    return result


def load_frontend_gui(path: Path) -> list[tuple[int, int, bytes]]:
    data = path.read_bytes()
    flag = data[0]
    ver, sz, count, entry_sz = struct.unpack_from("<IIII", data, 1)
    assert ver == 1 and entry_sz == 8, f"Unexpected FrontEnd.gui header: {flag}, {ver}, {entry_sz}"
    entries = [struct.unpack_from("<II", data, 17 + i * 8) for i in range(count)]
    screens = []
    for i, (h, off) in enumerate(entries):
        start = off + 9
        end = (entries[i + 1][1] + 9) if i + 1 < count else len(data)
        screens.append((h, start, data[start:end]))
    return screens


def main():
    txt_en = load_alltext(GAME_DIR / "DataPC/Language/AllTextEng.bin")
    txt_br = load_alltext(GAME_DIR / "DataPC/Language/AllTextBra.bin")
    screens = load_frontend_gui(GAME_DIR / "DataPC/FrontEnd.gui")

    print(f"Loaded AllTextEng ({len(txt_en)}), AllTextBra ({len(txt_br)}), FrontEnd.gui ({len(screens)} screens)")

    # Build fast lookup set of text hashes (exclude tiny/trivial hashes < 0x10000 to reduce false positives)
    valid_hashes = {h for h in txt_en.keys() if h >= 0x10000}

    md = [
        "# Worms W.M.D Frontend UI & Localization Map",
        "",
        f"- **AllTextEng.bin:** {len(txt_en)} strings",
        f"- **AllTextBra.bin:** {len(txt_br)} strings",
        f"- **FrontEnd.gui:** {len(screens)} screens/records",
        "",
    ]

    # 1. Search key Main Menu strings in AllText
    menu_keywords = [
        "Play", "Campaign", "Customise", "Customize", "Help & Options", "Options",
        "Quit", "Exit", "Multiplayer", "Training", "Extras", "Leaderboards",
        "Crafting", "Weapons", "Schemes", "Local Play", "Online", "Workshop"
    ]
    md.append("## Key Menu Strings (AllTextEng / AllTextBra)")
    key_hashes = {}
    for h, s in sorted(txt_en.items(), key=lambda kv: kv[1]):
        if s in menu_keywords or s.upper() in {k.upper() for k in menu_keywords}:
            br = txt_br.get(h, "")
            key_hashes[h] = (s, br)
            md.append(f"- `0x{h:08X}` — EN: `{s}` | PT-BR: `{br}`")
    md.append("")

    # 2. Scan all 79 screens in FrontEnd.gui for text hash hits + ASCII widget/texture strings
    md.append("## All 79 Screens in `DataPC/FrontEnd.gui`")
    main_candidates = []
    for idx, (shash, start, blob) in enumerate(screens):
        # Scan every byte offset for u32 matching AllText hashes (binary records may be unaligned!)
        hits = []
        seen_h = set()
        for pos in range(0, len(blob) - 3):
            val = struct.unpack_from("<I", blob, pos)[0]
            if val in valid_hashes and val not in seen_h:
                seen_h.add(val)
                en = txt_en[val]
                if len(en) <= 60:
                    hits.append((pos, val, en, txt_br.get(val, "")))

        ascii_strs = sorted(set(
            m.decode("ascii", "ignore")
            for m in re.findall(rb"[A-Za-z][A-Za-z0-9_./:-]{3,50}", blob)
        ))
        fe_tex = [s for s in ascii_strs if s.startswith(("FE_", "HU_", "UI_", "WMD_"))][:12]

        # Score if this looks like Main Menu
        en_set = {h[2].lower() for h in hits}
        score = sum(1 for k in ("play", "campaign", "customise", "customize", "help & options", "options", "quit", "exit", "training", "multiplayer", "extras") if any(k in e for e in en_set))
        if score >= 2:
            main_candidates.append((score, idx, shash, start, len(blob), hits, ascii_strs))

        sample_txt = ", ".join(f"{h[2]}" for h in hits[:8])
        md.append(f"### Screen #{idx:02d} — hash `0x{shash:08X}` (offset `0x{start:X}`, size `{len(blob)}` B, {len(hits)} text hits)")
        if sample_txt:
            md.append(f"- **Texts:** {sample_txt}")
        if fe_tex:
            md.append(f"- **Textures/IDs:** `{', '.join(fe_tex)}`")
        md.append("")

    OUT_MD.write_text("\n".join(md), encoding="utf-8")
    print(f"Wrote {OUT_MD}\n")

    print("=== KEY MENU STRING HASHES ===")
    for h, (en, br) in list(key_hashes.items())[:25]:
        print(f"  0x{h:08X}  EN={en!r:20s}  PT-BR={br!r}")

    print(f"\n=== TOP MAIN MENU CANDIDATES ({len(main_candidates)}) ===")
    main_candidates.sort(key=lambda x: -x[0])
    for score, idx, shash, start, sz, hits, ascii_strs in main_candidates[:8]:
        print(f"\n[Score {score}] Screen #{idx:02d} hash=0x{shash:08X} off=0x{start:X} size={sz}B")
        for pos, h, en, br in hits[:20]:
            print(f"    +0x{pos:04X}  0x{h:08X}  EN={en!r}  BR={br!r}")
        print(f"    ASCII sample: {ascii_strs[:15]}")


if __name__ == "__main__":
    main()
