#!/usr/bin/env python3
"""Enumerate every code site tied to the equip table / 0x84 equip count.
Writes re/equip_sites.txt."""
import os, sys, warnings
os.environ.setdefault("JAVA_HOME", "/home/mtdev/tools/jdk-25")
os.environ.setdefault("GHIDRA_INSTALL_DIR", "/home/mtdev/tools/ghidra")
_e = sys.stderr; sys.stderr = open(os.devnull, "w"); warnings.filterwarnings("ignore")
import pyghidra
pyghidra.start(install_dir=os.environ["GHIDRA_INSTALL_DIR"])
sys.stderr.close(); sys.stderr = _e

TABLE = 0x011E6160
N = 0x84
INTEREST = {N: "N", N * 4: "N*4", N * 8: "N*8", N * 0x1C: "N*0x1C", N * 2: "N*2", N - 1: "N-1", N + 1: "N+1"}
OUT = "/home/mtdev/ProjectWMD/re/equip_sites.txt"

with pyghidra.open_project("/home/mtdev/ProjectWMD/re/ghidra", "worms_wmd") as proj:
    with pyghidra.program_context(proj, "/Worms W.M.D.exe") as prog:
        fm = prog.getFunctionManager(); listing = prog.getListing(); rm = prog.getReferenceManager()
        af = prog.getAddressFactory()
        lines = []
        # 1) refs into the table (any field)
        lines.append("== refs into g_EquipTable (0x011E6160..+0xE70) and fields")
        for off in range(0, 0x1C):
            a = af.getAddress(hex(TABLE + off))
            for r in rm.getReferencesTo(a):
                f = fm.getFunctionContaining(r.getFromAddress())
                lines.append(f"TBL+{off:#x} {r.getFromAddress()} {f.getName() if f else '?'}@{f.getEntryPoint() if f else ''}")
        # also refs anywhere inside the table body (computed)
        a0 = af.getAddress(hex(TABLE)); a1 = af.getAddress(hex(TABLE + N * 0x1C + 4))
        it = rm.getReferenceDestinationIterator(a0, True)
        while it.hasNext():
            d = it.next()
            if d.compareTo(a1) > 0: break
            if d.getOffset() - TABLE < 0x1C: continue
            for r in rm.getReferencesTo(d):
                f = fm.getFunctionContaining(r.getFromAddress())
                lines.append(f"TBL@{d} {r.getFromAddress()} {f.getName() if f else '?'}")
        # 2) scalar operands of interest
        lines.append("== scalar operands")
        per_fn = {}
        for ins in listing.getInstructions(True):
            for i in range(ins.getNumOperands()):
                for o in ins.getOpObjects(i):
                    if hasattr(o, "getUnsignedValue"):
                        try: v = o.getUnsignedValue()
                        except Exception: continue
                        if v in INTEREST:
                            f = fm.getFunctionContaining(ins.getAddress())
                            key = f"{f.getName()}@{f.getEntryPoint()}" if f else "?"
                            per_fn.setdefault(key, []).append(f"{ins.getAddress()} [{INTEREST[v]}] {ins}")
        for k in sorted(per_fn):
            lines.append(f"-- {k} ({len(per_fn[k])})")
            lines.extend("   " + x for x in per_fn[k])
        open(OUT, "w").write("\n".join(lines))
        print("functions:", len(per_fn), "lines:", len(lines))
