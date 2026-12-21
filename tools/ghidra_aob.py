#!/usr/bin/env python3
"""
Generate relocation-safe, unique AOB patterns straight from the Ghidra project
(the original GOG exe is no longer on disk; Ghidra holds the plaintext image + relocation table).

Usage (run with the pyghidra venv python):
  ghidra_aob.py 0x0044CCA0            function start (back=0)
  ghidra_aob.py 0x007054F3:12         call site: pattern starts 12 bytes BEFORE the address
  ghidra_aob.py --verify "55 8B EC ?? 6A"   count matches of a pattern in .text
  ghidra_aob.py --global 0x0E0765B8   AOB around the first .text xref that loads/stores this global

Output line format (paste into src/core/addresses.cpp resolver):
  { "<offset-from-match-to-target>", "<pattern>" }
Notes: wildcards = .reloc'd absolute addresses and E8/E9 rel32 targets. Patterns containing CC padding runs
are rejected (padding differs between builds). Steam exe is SteamStub-encrypted on disk, so final validation
is the runtime log: `wmd.py log` -> "Resolved N/N symbols (build=STEAM)" and no "[Addr] MISS".
"""
import os
import struct
import sys
import warnings

os.environ.setdefault("JAVA_HOME", "/home/mtdev/tools/jdk-25")
os.environ.setdefault("GHIDRA_INSTALL_DIR", "/home/mtdev/tools/ghidra")
_e = sys.stderr
sys.stderr = open(os.devnull, "w")
warnings.filterwarnings("ignore")
import pyghidra  # noqa: E402

pyghidra.start(install_dir=os.environ["GHIDRA_INSTALL_DIR"])
sys.stderr.close()
sys.stderr = _e

from jpype import JArray, JByte  # noqa: E402

PROJECT_DIR = "/home/mtdev/ProjectWMD/re/ghidra"
PROJECT_NAME = "worms_wmd"
PROGRAM_NAME = "/Worms W.M.D.exe"


def load(prog):
    mem = prog.getMemory()
    af = prog.getAddressFactory()
    blk = mem.getBlock(".text")
    start = blk.getStart().getOffset()
    size = int(blk.getSize())
    buf = JArray(JByte)(size)
    mem.getBytes(blk.getStart(), buf)
    text = bytes(b & 0xFF for b in buf)
    relocs = set()
    it = prog.getRelocationTable().getRelocations()
    while it.hasNext():
        a = it.next().getAddress().getOffset()
        for k in range(4):
            relocs.add(a + k)
    return start, text, relocs


def make_pattern(start, text, relocs, va, length):
    off = va - start
    bs = bytearray(text[off:off + length])
    mask = bytearray([1] * len(bs))
    i = 0
    while i < len(bs):
        if va + i in relocs:
            mask[i] = 0
            bs[i] = 0
            i += 1
            continue
        if bs[i] in (0xE8, 0xE9) and off + i + 5 <= len(text):
            rel = struct.unpack_from("<i", text, off + i + 1)[0]
            tgt = va + i + 5 + rel
            if start <= tgt < start + len(text):
                for k in range(1, 5):
                    if i + k < len(bs):
                        mask[i + k] = 0
                        bs[i + k] = 0
                i += 5
                continue
        i += 1
    return bytes(bs), bytes(mask)


def count(text, pat, mask, cap=3):
    first = next((i for i, m in enumerate(mask) if m), None)
    if first is None:
        return 99
    fb = pat[first:first + 1]
    pos, hits, plen = first, 0, len(pat)
    while True:
        idx = text.find(fb, pos, len(text) - plen + first + 1)
        if idx == -1:
            return hits
        base = idx - first
        if all((not mask[k]) or text[base + k] == pat[k] for k in range(plen)):
            hits += 1
            if hits >= cap:
                return hits
        pos = idx + 1


def fmt(pat, mask):
    return " ".join(f"{pat[i]:02X}" if mask[i] else "??" for i in range(len(pat)))


def find_unique(start, text, relocs, target, back=0, lo=20, hi=96):
    va = target - back
    for n in range(lo, hi + 1, 2):
        pat, mask = make_pattern(start, text, relocs, va, n)
        if any(mask[i] and mask[i + 1] and pat[i] == 0xCC and pat[i + 1] == 0xCC for i in range(len(pat) - 1)):
            return None
        if sum(mask) < 12:
            continue
        if count(text, pat, mask) == 1:
            return fmt(pat, mask)
    return None


def parse_pat(s):
    toks = s.split()
    pat = bytes(0 if t.startswith("?") else int(t, 16) for t in toks)
    mask = bytes(0 if t.startswith("?") else 1 for t in toks)
    return pat, mask


def main():
    args = sys.argv[1:]
    if not args:
        print(__doc__)
        return
    with pyghidra.open_project(PROJECT_DIR, PROJECT_NAME) as proj:
        with pyghidra.program_context(proj, PROGRAM_NAME) as prog:
            start, text, relocs = load(prog)
            if args[0] == "--verify":
                pat, mask = parse_pat(args[1])
                print(f"matches in .text (cap 3): {count(text, pat, mask)}")
                return
            if args[0] == "--global":
                for g in args[1:]:
                    gva = int(g, 16)
                    needle = struct.pack("<I", gva)
                    pos, shown = 0, 0
                    while shown < 1:
                        idx = text.find(needle, pos)
                        if idx == -1:
                            break
                        va = start + idx
                        if va in relocs:
                            p = find_unique(start, text, relocs, va, back=12, lo=20, hi=56)
                            if p:
                                print(f'  {{ "g_0x{gva:08X}", 12, "{p}" }}, // xref @ 0x{va:08X}; disp32 is at match+12 (resolveGlobal dispOff=12)')
                                shown += 1
                        pos = idx + 1
                    if not shown:
                        print(f"  FAIL global 0x{gva:08X}: no unique relocation-safe xref pattern")
                return
            for a in args:
                addr, _, back = a.partition(":")
                va = int(addr, 16)
                b = int(back) if back else 0
                p = find_unique(start, text, relocs, va, back=b)
                if p is None and b == 0:
                    for bb in (6, 16, 20):
                        p = find_unique(start, text, relocs, va, back=bb)
                        if p:
                            b = bb
                            break
                if p:
                    print(f'  {{ "0x{va:08X}", {b}, "{p}" }},')
                else:
                    print(f"  FAIL 0x{va:08X}: no unique pattern (try another back offset or a nearby anchor)")


if __name__ == "__main__":
    main()
