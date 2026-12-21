#!/usr/bin/env python3
"""
Worms W.M.D Quick Reconnaissance Script (Milestone 1 & 2)
Inspects the game installation folder, PE imports/sections/RTTI, and WAD/TOC files
without dumping massive raw outputs into context.
"""
import os
import re
import struct
import sys
from pathlib import Path

PROXY_CANDIDATES = {
    "version.dll", "winmm.dll", "dinput8.dll", "dsound.dll",
    "dxgi.dll", "d3d11.dll", "xinput1_3.dll", "xinput1_4.dll", "winhttp.dll"
}


def parse_pe_basic(exe_path: Path) -> dict:
    data = exe_path.read_bytes()
    info = {"size_mb": round(len(data) / (1024 * 1024), 2), "arch": "unknown", "sections": [], "imports": []}

    if data[:2] != b"MZ":
        return info
    pe_off = struct.unpack_from("<I", data, 0x3C)[0]
    if data[pe_off:pe_off + 4] != b"PE\x00\x00":
        return info

    machine, num_sections = struct.unpack_from("<HH", data, pe_off + 4)
    opt_size = struct.unpack_from("<H", data, pe_off + 20)[0]
    info["arch"] = {0x8664: "x86_64 (64-bit)", 0x14C: "x86 (32-bit)"}.get(machine, hex(machine))

    opt_off = pe_off + 24
    magic = struct.unpack_from("<H", data, opt_off)[0]
    is_pe32_plus = (magic == 0x20B)

    sec_off = opt_off + opt_size
    sections = []
    for i in range(num_sections):
        s_off = sec_off + i * 40
        name = data[s_off:s_off + 8].rstrip(b"\x00").decode("ascii", errors="replace")
        vsize, vaddr, rsize, roff = struct.unpack_from("<IIII", data, s_off + 8)
        sections.append((name, vaddr, vsize, roff, rsize))
        info["sections"].append(f"{name} (VA=0x{vaddr:X}, RawSize={rsize})")

    def rva_to_off(rva: int):
        for _, vaddr, vsize, roff, rsize in sections:
            span = max(vsize, rsize)
            if vaddr <= rva < vaddr + span:
                return roff + (rva - vaddr)
        return None

    # DataDirectory[1] = Import Table
    dd_off = opt_off + (112 if is_pe32_plus else 96)
    imp_rva, imp_size = struct.unpack_from("<II", data, dd_off + 8)
    if imp_rva:
        off = rva_to_off(imp_rva)
        while off is not None and off + 20 <= len(data):
            orig_first, ts, fwd, name_rva, first_thunk = struct.unpack_from("<IIIII", data, off)
            if orig_first == 0 and name_rva == 0 and first_thunk == 0:
                break
            n_off = rva_to_off(name_rva)
            if n_off is not None:
                end = data.find(b"\x00", n_off, n_off + 256)
                if end != -1:
                    info["imports"].append(data[n_off:end].decode("ascii", errors="replace"))
            off += 20

    # RTTI class names (MSVC: .?AVClassName@@)
    rtti = sorted(set(m.decode("ascii", errors="ignore") for m in re.findall(rb"\.\?AV[A-Za-z0-9_@:]+@@", data)))
    info["rtti_count"] = len(rtti)
    info["rtti_weapons"] = [r for r in rtti if any(k in r.lower() for k in ("weapon", "proj", "bazooka", "grenade", "craft", "scheme", "invent"))][:40]
    info["rtti_ui"] = [r for r in rtti if any(k in r.lower() for k in ("menu", "screen", "button", "widget", "panel", "ui", "dialog", "frontend"))][:40]

    # Interesting ASCII strings (PDB path, engine/UI/weapon hints)
    pdb = [m.decode("ascii", errors="ignore") for m in re.findall(rb"[A-Za-z]:\\[^\x00]{4,180}\.pdb", data)]
    info["pdb"] = pdb[:5]
    info["has_lua"] = bool(re.search(rb"luaL_newstate|lua_pcall", data))
    info["has_qt"] = any("qt5" in imp.lower() for imp in info["imports"]) or bool(re.search(rb"Qt5Core", data))
    return info


def main():
    if len(sys.argv) < 2:
        print("Usage: python3 inspect_game.py <path-to-WormsWMD-folder>")
        sys.exit(1)

    game_dir = Path(sys.argv[1]).expanduser().resolve()
    if not game_dir.exists():
        print(f"ERROR: Directory not found: {game_dir}")
        sys.exit(1)

    lines = [f"# Worms W.M.D Reconnaissance Report", f"", f"- **Directory:** `{game_dir}`", ""]

    # Top-level layout
    lines.append("## Top-Level Files & Folders")
    for p in sorted(game_dir.iterdir()):
        kind = "DIR" if p.is_dir() else f"{round(p.stat().st_size / (1024*1024), 2)} MB"
        lines.append(f"- `{p.name}` ({kind})")
    lines.append("")

    # Find main executable(s)
    exes = sorted([p for p in game_dir.glob("*.exe")] + [p for p in game_dir.glob("*x64")])
    for exe in exes:
        lines.append(f"## Binary: `{exe.name}`")
        if exe.suffix.lower() == ".exe":
            pe = parse_pe_basic(exe)
            lines.append(f"- **Size:** {pe['size_mb']} MB")
            lines.append(f"- **Architecture:** {pe['arch']}")
            lines.append(f"- **PDB hints:** {pe['pdb'] or 'none'}")
            lines.append(f"- **Lua detected:** {pe['has_lua']} | **Qt5 detected:** {pe['has_qt']}")
            lines.append(f"- **Total MSVC RTTI classes:** {pe['rtti_count']}")
            proxies = [imp for imp in pe["imports"] if imp.lower() in PROXY_CANDIDATES]
            lines.append(f"- **Best Proxy DLL candidates:** `{', '.join(proxies) if proxies else 'check full imports'}`")
            lines.append(f"- **All DLL imports ({len(pe['imports'])}):** `{', '.join(pe['imports'])}`")
            lines.append("")
            if pe["rtti_ui"]:
                lines.append("### Sample UI RTTI Classes (up to 40)")
                for r in pe["rtti_ui"]:
                    lines.append(f"- `{r}`")
                lines.append("")
            if pe["rtti_weapons"]:
                lines.append("### Sample Weapon/Scheme RTTI Classes (up to 40)")
                for r in pe["rtti_weapons"]:
                    lines.append(f"- `{r}`")
                lines.append("")
        else:
            lines.append(f"- Non-PE binary ({round(exe.stat().st_size / (1024*1024), 2)} MB) — inspect with `file`/`readelf`/`nm -C`.")
            lines.append("")

    # Inspect key data folders
    for sub in ("wads", "uidata", "DataPC", "CommonData"):
        d = game_dir / sub
        if d.exists():
            files = sorted(d.rglob("*"))
            file_only = [f for f in files if f.is_file()]
            lines.append(f"## Folder `{sub}/` ({len(file_only)} files)")
            for f in file_only[:30]:
                rel = f.relative_to(d)
                hdr = ""
                try:
                    with f.open("rb") as fp:
                        magic = fp.read(8)
                    hdr = f" magic={magic!r}"
                except Exception:
                    pass
                lines.append(f"- `{rel}` ({round(f.stat().st_size / 1024, 1)} KB){hdr}")
            if len(file_only) > 30:
                lines.append(f"- ... (+{len(file_only) - 30} more files)")
            lines.append("")

    report = "\n".join(lines)
    out_path = Path(__file__).resolve().parent.parent / "docs" / "RECON.md"
    out_path.write_text(report, encoding="utf-8")
    print(f"Report written to {out_path}")
    print("\n".join(lines[:60]))


if __name__ == "__main__":
    main()
