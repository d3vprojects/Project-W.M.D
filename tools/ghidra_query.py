#!/usr/bin/env python3
"""Query the pre-analyzed Worms W.M.D Ghidra project.

Commands (can be chained, separated by ';;'):
  str <regex>          find defined strings matching regex, print xref'ing functions
  xref <hex>           list references to address (with containing function)
  vt <ClassName>       find vftable symbol(s) for an RTTI class and list slots
  sym <regex>          search symbol names
  dec <hex>            decompile function containing address
  bytes <hex> <n>      dump n bytes
"""
import os, re, sys, warnings

os.environ.setdefault("JAVA_HOME", "/home/mtdev/tools/jdk-25")
os.environ.setdefault("GHIDRA_INSTALL_DIR", "/home/mtdev/tools/ghidra")
_e = sys.stderr; sys.stderr = open(os.devnull, "w"); warnings.filterwarnings("ignore")
import pyghidra
pyghidra.start(install_dir=os.environ["GHIDRA_INSTALL_DIR"])
sys.stderr.close(); sys.stderr = _e

from ghidra.app.decompiler import DecompInterface
from ghidra.util.task import ConsoleTaskMonitor
from ghidra.program.model.data import StringDataInstance

PROJECT_DIR = "/home/mtdev/ProjectWMD/re/ghidra"


def run(prog, cmds):
    fm = prog.getFunctionManager(); af = prog.getAddressFactory()
    rm = prog.getReferenceManager(); st = prog.getSymbolTable(); mem = prog.getMemory()
    listing = prog.getListing(); mon = ConsoleTaskMonitor()
    dec = DecompInterface(); dec.openProgram(prog)
    A = lambda h: af.getAddress(h if h.startswith("0x") else "0x" + h)

    def fname(addr):
        f = fm.getFunctionContaining(addr)
        return f"{f.getName()}@{f.getEntryPoint()}" if f else "?"

    for c in cmds:
        p = c.strip().split(None, 1)
        if not p: continue
        op, arg = p[0], (p[1] if len(p) > 1 else "")
        print(f"\n##### {op} {arg}")
        if op == "str":
            rx = re.compile(arg); n = 0
            for d in listing.getDefinedData(True):
                if not d.hasStringValue(): continue
                v = str(d.getValue())
                if not rx.search(v): continue
                refs = [fname(r.getFromAddress()) + f"[{r.getFromAddress()}]" for r in rm.getReferencesTo(d.getAddress())]
                print(f"{d.getAddress()} {v!r:.80} <- {', '.join(refs[:6])}")
                n += 1
                if n > 60: break
        elif op == "xref":
            for r in rm.getReferencesTo(A(arg)):
                print(f"{r.getFromAddress()} {r.getReferenceType()} in {fname(r.getFromAddress())}")
        elif op == "sym":
            rx = re.compile(arg); n = 0
            for s in st.getAllSymbols(True):
                nm = s.getName(True)
                if rx.search(nm):
                    print(s.getAddress(), nm); n += 1
                    if n > 80: break
        elif op == "vt":
            for s in st.getAllSymbols(True):
                nm = s.getName(True)
                if nm.endswith("vftable") and re.search(r"(^|::)" + re.escape(arg) + r"::", nm):
                    a = s.getAddress(); print("VFTABLE", a, nm)
                    for i in range(80):
                        v = mem.getInt(a.add(i * 4)) & 0xffffffff
                        if not (0x401000 <= v < 0x1000000): break
                        tgt = A(hex(v)); f = fm.getFunctionAt(tgt)
                        print(f"  [{i:2}] +0x{i*4:03X} {v:08X} {f.getName() if f else ''}")
                        if i > 0 and st.getPrimarySymbol(a.add(i * 4)) is not None: pass
        elif op == "dec":
            f = fm.getFunctionContaining(A(arg))
            if not f: print("NO FUNCTION"); continue
            r = dec.decompileFunction(f, 60, mon)
            print(f"// {f.getName()} @ {f.getEntryPoint()}")
            print(r.getDecompiledFunction().getC() if r.decompileCompleted() else r.getErrorMessage())
        elif op == "bytes":
            h, n = arg.split(); b = bytearray(int(n))
            for i in range(int(n)): b[i] = mem.getByte(A(h).add(i)) & 0xff
            print(b.hex(" "))


def main():
    cmds = " ".join(sys.argv[1:]).split(";;")
    with pyghidra.open_project(PROJECT_DIR, "worms_wmd") as proj:
        with pyghidra.program_context(proj, "/Worms W.M.D.exe") as prog:
            run(prog, cmds)


if __name__ == "__main__":
    main()
