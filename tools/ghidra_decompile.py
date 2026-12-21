#!/usr/bin/env python3
"""Decompile one or more addresses from the pre-analyzed Worms W.M.D Ghidra project."""
import os
import sys
import warnings

os.environ.setdefault("JAVA_HOME", "/home/mtdev/tools/jdk-25")
os.environ.setdefault("GHIDRA_INSTALL_DIR", "/home/mtdev/tools/ghidra")

# Silence harmless pyghidra.properties jpype noise on stderr during startup
_orig_stderr = sys.stderr
sys.stderr = open(os.devnull, "w")
warnings.filterwarnings("ignore")

import pyghidra
pyghidra.start(install_dir=os.environ["GHIDRA_INSTALL_DIR"])

sys.stderr.close()
sys.stderr = _orig_stderr

from ghidra.app.decompiler import DecompInterface
from ghidra.util.task import ConsoleTaskMonitor

PROJECT_DIR = "/home/mtdev/ProjectWMD/re/ghidra"
PROJECT_NAME = "worms_wmd"
PROGRAM_NAME = "/Worms W.M.D.exe"


def main():
    if len(sys.argv) < 2:
        print("Usage: ghidra_decompile.py <hex_addr> [hex_addr ...]")
        sys.exit(1)
    addrs = [int(a, 16) for a in sys.argv[1:]]

    with pyghidra.open_project(PROJECT_DIR, PROJECT_NAME) as proj:
        with pyghidra.program_context(proj, PROGRAM_NAME) as prog:
            decomp = DecompInterface()
            decomp.openProgram(prog)
            fm = prog.getFunctionManager()
            af = prog.getAddressFactory()
            mon = ConsoleTaskMonitor()

            for a in addrs:
                addr = af.getAddress(f"0x{a:08X}")
                fn = fm.getFunctionContaining(addr)
                if not fn:
                    print(f"=== 0x{a:08X}: NO FUNCTION ===")
                    continue
                res = decomp.decompileFunction(fn, 30, mon)
                print(f"\n// ==================== {fn.getName()} @ {fn.getEntryPoint()} ====================")
                if res.decompileCompleted():
                    print(res.getDecompiledFunction().getC())
                else:
                    print("// DECOMPILE FAILED:", res.getErrorMessage())


if __name__ == "__main__":
    main()
