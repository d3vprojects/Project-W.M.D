#!/usr/bin/env python3
"""
ProjectWMD helper CLI: compact, token-lean status / build / log / find / aob / launch.

Usage:
  wmd.py status                      one-shot project state (build freshness, deploy, last log digest)
  wmd.py build [--no-deploy]         make + deploy dinput8.dll, prints only warnings/errors
  wmd.py log [-n 40]                 digest of projectwmd.log (resolver, hooks, misses, crashes, tail)
  wmd.py find TERM [TERM ...] [--kind enums|classes|symbols|offsets|source|all] [--max 40]
  wmd.py aob ADDR[:BACK] [...]       relocation-safe unique AOB(s) from the Ghidra project (see ghidra_aob.py)
  wmd.py launch                      launch the game through Steam (detached)
"""
import argparse
import hashlib
import os
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path("/home/mtdev/ProjectWMD")
GAME = Path("/mnt/HD2/SteamLibrary/steamapps/common/WormsWMD")
BUILD_DLL = ROOT / "build" / "dinput8.dll"
GAME_DLL = GAME / "dinput8.dll"
LOG = GAME / "projectwmd.log"
DWARF = ROOT / "re" / "linux_dwarf"
OFFSETS = ROOT / "docs" / "OFFSETS.md"
PROXY_DIR = ROOT / "src" / "proxy"


def sha(p: Path) -> str:
    if not p.exists():
        return "-"
    return hashlib.sha1(p.read_bytes()).hexdigest()[:10]


def newest_src_mtime() -> float:
    newest = 0.0
    for sub in ("src",):
        for f in (ROOT / sub).rglob("*"):
            if f.suffix in (".cpp", ".h", ".def") or f.name == "Makefile":
                newest = max(newest, f.stat().st_mtime)
    return newest


def read_log() -> list[str]:
    if not LOG.exists():
        return []
    return LOG.read_text(encoding="utf-8", errors="replace").replace("\r", "").splitlines()


def log_digest(lines: list[str], tail: int) -> str:
    if not lines:
        return "  (no projectwmd.log yet - game never launched with the DLL)"
    out = []
    # Only the LAST session (log is appended per launch; a session starts with the 'loaded!' banner)
    start = 0
    for i, l in enumerate(lines):
        if "ProjectWMD Core" in l and "loaded!" in l:
            start = i
    sess = lines[start:]
    key = [l for l in sess if re.search(r"Resolved \d+/\d+|MISS|Hooks installed|MAIN MENU READY|ERROR|WARN|SteamStub|\.text ready", l)]
    for l in key[:30]:
        out.append("  " + l[:200])
    fatals = [l for l in sess if "FATAL CRASH" in l]
    if fatals:
        uniq = {}
        for l in fatals:
            m = re.search(r"code=(\w+) eip=(\w+) fault=(\w+)", l)
            k = m.groups() if m else l
            uniq[k] = uniq.get(k, 0) + 1
        out.append(f"  !! {len(fatals)} FATAL CRASH lines ({len(uniq)} unique): first = {fatals[0][:220]}")
    out.append(f"  --- last {tail} lines ---")
    out += ["  " + l[:200] for l in sess[-tail:]]
    return "\n".join(out)


def cmd_status(_):
    src_m = newest_src_mtime()
    dll_m = BUILD_DLL.stat().st_mtime if BUILD_DLL.exists() else 0
    print(f"ROOT      {ROOT}")
    print(f"GAME      {GAME}  exists={GAME.exists()}  exe={(GAME / 'Worms W.M.D.exe').exists()}")
    print(f"BUILD     dll={'yes' if dll_m else 'NO'} sha={sha(BUILD_DLL)}  stale={'YES (src newer -> run build)' if src_m > dll_m else 'no'}")
    print(f"DEPLOYED  sha={sha(GAME_DLL)}  matches_build={sha(GAME_DLL) == sha(BUILD_DLL)}")
    print(f"MODS      {', '.join(sorted(p.name for p in (ROOT / 'mods').iterdir() if p.is_dir()))}")
    print(f"DWARF     {'ok' if (DWARF / 'enums.txt').exists() else 'MISSING (run tools/extract_linux_dwarf.py)'}  GHIDRA {'ok' if (ROOT / 're/ghidra/worms_wmd.gpr').exists() else 'MISSING'}")
    running = subprocess.run(["pgrep", "-f", "Worms W.M.D.exe"], capture_output=True, text=True).stdout.split()
    print(f"RUNNING   {'yes pid=' + ','.join(running) if running else 'no'}")
    print("LAST LOG:")
    print(log_digest(read_log(), 8))


def cmd_build(a):
    r = subprocess.run(["make", "-C", str(PROXY_DIR), "all"], capture_output=True, text=True)
    text = (r.stdout + r.stderr)
    diag = [l for l in text.splitlines() if re.search(r"error|warning|undefined reference|\*\*\*", l)]
    if r.returncode != 0:
        print("BUILD FAILED")
        print("\n".join(diag[:40]) or text[-2000:])
        sys.exit(1)
    print(f"BUILD OK sha={sha(BUILD_DLL)}  warnings={sum('warning' in l for l in diag)}")
    for l in diag[:20]:
        print("  " + l[:220])
    if not a.no_deploy:
        subprocess.run(["cp", "-f", str(BUILD_DLL), str(GAME_DLL)], check=True)
        print(f"DEPLOYED -> {GAME_DLL}")


def cmd_log(a):
    print(log_digest(read_log(), a.n))


def blocks(path: Path):
    if not path.exists():
        return []
    return path.read_text(encoding="utf-8", errors="replace").split("\n\n")


def cmd_find(a):
    terms = [t.lower() for t in a.terms]
    mx = a.max
    kinds = ["enums", "classes", "symbols", "offsets", "source"] if a.kind == "all" else [a.kind]

    def hit(s: str) -> bool:
        s = s.lower()
        return all(t in s for t in terms)

    for kind in kinds:
        printed = 0
        print(f"## {kind}")
        if kind in ("enums", "classes"):
            for b in blocks(DWARF / f"{kind}.txt"):
                head = b.split("\n", 1)[0]
                if hit(head):  # name match: print whole block (capped)
                    ls = b.splitlines()
                    print("\n".join(ls[:60]) + (f"\n    ... (+{len(ls) - 60} more lines)" if len(ls) > 60 else ""))
                    printed += 1
                elif hit(b) and printed < mx:  # member/enumerator match: print only matching lines
                    name = head.split(" ")[1] if " " in head else head
                    for l in b.splitlines()[1:]:
                        if hit(l):
                            print(f"  [{name}] {l.strip()}")
                            printed += 1
                if printed >= mx:
                    print("  (capped, refine terms or raise --max)")
                    break
        elif kind == "symbols":
            for l in (DWARF / "symbols.txt").read_text(encoding="utf-8", errors="replace").splitlines():
                if hit(l):
                    print("  " + l[:200])
                    printed += 1
                    if printed >= mx:
                        print("  (capped)")
                        break
        elif kind == "source":
            for l in (DWARF / "source_files.txt").read_text(encoding="utf-8", errors="replace").splitlines():
                if hit(l):
                    print("  " + l)
                    printed += 1
                    if printed >= mx:
                        print("  (capped)")
                        break
        elif kind == "offsets":
            for i, l in enumerate(OFFSETS.read_text(encoding="utf-8", errors="replace").splitlines(), 1):
                if hit(l):
                    print(f"  L{i}: {l[:220]}")
                    printed += 1
                    if printed >= mx:
                        print("  (capped)")
                        break
        if printed == 0:
            print("  (no match)")


def cmd_aob(a):
    py = "/home/mtdev/.local/share/uv/tools/pyghidra-mcp/bin/python"
    os.execv(py, [py, str(ROOT / "tools" / "ghidra_aob.py")] + a.addrs)


def cmd_launch(_):
    subprocess.Popen(["bash", str(ROOT / "tools" / "launch_worms.sh")], stdout=subprocess.DEVNULL,
                     stderr=subprocess.DEVNULL, start_new_session=True)
    print("Launched via Steam (steam://rungameid/327030). Check `wmd.py log` after the main menu.")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sp = ap.add_subparsers(dest="cmd", required=True)
    sp.add_parser("status").set_defaults(fn=cmd_status)
    b = sp.add_parser("build")
    b.add_argument("--no-deploy", action="store_true")
    b.set_defaults(fn=cmd_build)
    lg = sp.add_parser("log")
    lg.add_argument("-n", type=int, default=40)
    lg.set_defaults(fn=cmd_log)
    f = sp.add_parser("find")
    f.add_argument("terms", nargs="+")
    f.add_argument("--kind", default="all", choices=["all", "enums", "classes", "symbols", "offsets", "source"])
    f.add_argument("--max", type=int, default=40)
    f.set_defaults(fn=cmd_find)
    ao = sp.add_parser("aob")
    ao.add_argument("addrs", nargs="+")
    ao.set_defaults(fn=cmd_aob)
    sp.add_parser("launch").set_defaults(fn=cmd_launch)
    a = ap.parse_args()
    a.fn(a)


if __name__ == "__main__":
    main()
