#!/usr/bin/env python3
"""
Extract deduplicated game C++ symbols, source files, enums, and class/struct layouts
from the unstripped Linux 64-bit Worms W.M.D binary (Steam depot 327035) into
ProjectWMD/re/linux_dwarf/ for fast reverse-engineering reference.
"""
import os
import re
import subprocess
import sys
from pathlib import Path

BIN_PATH = Path(
    sys.argv[1]
    if len(sys.argv) > 1
    else "/home/mtdev/.steam/debian-installation/steamrt64/steamapps/content/app_327030/depot_327035/Worms W.M.Dx64"
)
OUT_DIR = Path("/home/mtdev/ProjectWMD/re/linux_dwarf")
OUT_DIR.mkdir(parents=True, exist_ok=True)

SKIP_PREFIXES = (
    "std::", "__gnu_cxx::", "__cxxabiv1::", "boost::", "QWidget", "QObject", "QString",
    "QByteArray", "QList", "QVector", "QMap", "QHash", "QVariant", "QMeta", "QCore",
    "QGui", "QApplication", "QWindow", "QEvent", "QPaint", "QFont", "QColor", "QImage",
    "QPixmap", "QIcon", "QRect", "QPoint", "QSize", "QTransform", "QMatrix", "QBrush",
    "QPen", "QRegion", "QPalette", "QStyle", "QAction", "QMenu", "QLayout", "QThread",
    "QMutex", "QWaitCondition", "QTimer", "QFile", "QDir", "QIODevice", "QTextStream",
    "QDataStream", "QDebug", "QUrl", "QRegExp", "QRegularExpression", "QLocale",
    "FT_", "png_", "z_", "hb_", "FMOD::", "curl_", "ASN1_", "EVP_", "SSL_", "X509_",
    "BIO_", "BN_", "RSA_", "EC_", "SHA", "MD5", "AES_", "CRYPTO_", "PKCS", "OCSP_",
    "CMS_", "CONF_", "ENGINE_", "ERR_", "LHASH_", "OBJ_", "PEM_", "RAND_", "STORE_",
    "TS_", "X509V3_", "Json::", "rapidjson",
    "_IO_", "__", "pthread_", "sigaction", "sigset", "sockaddr",
    "addrinfo", "dirent", "timespec", "timeval", "rusage", "rlimit",
    "ucontext", "mcontext", "epoll_", "pollfd", "msghdr", "cmsghdr",
    "iovec", "cpu_set", "lconv", "div_t", "ldiv_t", "lldiv_t",
    "drand48", "termios", "winsize", "flock", "utsname",
    "Elf64_", "Elf32_", "dl_phdr", "link_map", "r_debug", "xcb_",
)

def is_noise_name(name: str) -> bool:
    if not name or name.startswith("_") or name.startswith("."):
        return True
    for p in SKIP_PREFIXES:
        if name.startswith(p):
            return True
    return False

print(f"[1/3] Extracting demangled symbols from {BIN_PATH.name}...")
nm_proc = subprocess.run(
    ["nm", "-C", "--defined-only", str(BIN_PATH)],
    stdout=subprocess.PIPE,
    stderr=subprocess.DEVNULL,
    text=True,
    check=True,
)
sym_lines = []
for line in nm_proc.stdout.splitlines():
    parts = line.split(" ", 2)
    if len(parts) < 3:
        continue
    addr, stype, name = parts
    if stype not in ("T", "t", "W", "w", "D", "d", "B", "b", "R", "r"):
        continue
    if is_noise_name(name):
        continue
    sym_lines.append(f"{stype} {name}")
sym_lines = sorted(set(sym_lines))
(OUT_DIR / "symbols.txt").write_text("\n".join(sym_lines) + "\n", encoding="utf-8")
print(f"      Wrote {len(sym_lines)} game symbols -> symbols.txt")

print("[2/3] Streaming DWARF .debug_info for source files, enums, and classes/structs...")
proc = subprocess.Popen(
    ["readelf", "--debug-dump=info", str(BIN_PATH)],
    stdout=subprocess.PIPE,
    stderr=subprocess.DEVNULL,
    text=True,
    bufsize=1024 * 1024,
)

tag_re = re.compile(r"^\s*<(\d+)><[0-9a-f]+>:\s+Abbrev Number:\s+\d+\s+\((DW_TAG_\w+)\)")
attr_str_re = re.compile(r"DW_AT_name\s*:\s*(?:\([^)]+\):\s*)?(.*)$")
attr_cval_re = re.compile(r"DW_AT_const_value\s*:\s*(-?\d+)")
attr_bsize_re = re.compile(r"DW_AT_byte_size\s*:\s*(\d+)")
attr_mloc_re = re.compile(r"DW_AT_data_member_location\s*:\s*(?:0x([0-9a-f]+)|(\d+))")
attr_decl_re = re.compile(r"DW_AT_declaration\s*:\s*1")

source_files = set()
enums = {}        # enum_name -> list of (name, val)
classes = {}      # class_name -> (byte_size, list of (off, member_name))

cur_enum = None          # [depth, name, items]
cur_enum_item = None     # [depth, name, val]
cls_stack = []           # stack of [depth, name, size, members, is_decl]
cur_member = None        # [depth, name, off]

def flush_enum():
    global cur_enum, cur_enum_item
    if cur_enum_item and cur_enum:
        _, iname, ival = cur_enum_item
        if iname is not None and ival is not None:
            cur_enum[2].append((iname, ival))
    cur_enum_item = None
    if cur_enum:
        _, ename, items = cur_enum
        if ename and items and not is_noise_name(ename):
            if ename not in enums or len(items) > len(enums[ename]):
                enums[ename] = items
    cur_enum = None

def flush_top_cls():
    global cur_member
    if cur_member and cls_stack:
        _, mname, moff = cur_member
        if mname:
            cls_stack[-1][3].append((moff, mname))
    cur_member = None
    if cls_stack:
        _, cname, csize, members, is_decl = cls_stack.pop()
        if cname and not is_decl and members and not is_noise_name(cname):
            if cname not in classes or len(members) > len(classes[cname][1]):
                classes[cname] = (csize, members)

in_cu_header = False

for line in proc.stdout:
    m = tag_re.match(line)
    if m:
        depth = int(m.group(1))
        tag = m.group(2)

        if cur_enum_item and depth <= cur_enum_item[0]:
            if cur_enum:
                _, iname, ival = cur_enum_item
                if iname is not None and ival is not None:
                    cur_enum[2].append((iname, ival))
            cur_enum_item = None
        if cur_enum and depth <= cur_enum[0]:
            flush_enum()

        if cur_member and depth <= cur_member[0]:
            if cls_stack:
                _, mname, moff = cur_member
                if mname:
                    cls_stack[-1][3].append((moff, mname))
            cur_member = None
        while cls_stack and depth <= cls_stack[-1][0]:
            flush_top_cls()

        in_cu_header = False
        if tag == "DW_TAG_compile_unit":
            in_cu_header = True
        elif tag == "DW_TAG_enumeration_type":
            cur_enum = [depth, None, []]
        elif tag == "DW_TAG_enumerator" and cur_enum and depth == cur_enum[0] + 1:
            cur_enum_item = [depth, None, None]
        elif tag in ("DW_TAG_class_type", "DW_TAG_structure_type"):
            cls_stack.append([depth, None, 0, [], False])
        elif tag == "DW_TAG_member" and cls_stack and depth == cls_stack[-1][0] + 1:
            cur_member = [depth, None, -1]
        continue

    if in_cu_header:
        am = attr_str_re.search(line)
        if am:
            p = am.group(1).strip()
            if p and not p.startswith("/usr/") and not p.startswith(".."):
                source_files.add(p)
        continue

    if cur_enum_item:
        am = attr_str_re.search(line)
        if am:
            cur_enum_item[1] = am.group(1).strip()
            continue
        cm = attr_cval_re.search(line)
        if cm:
            cur_enum_item[2] = int(cm.group(1))
            continue
        continue

    if cur_enum and cur_enum[1] is None:
        am = attr_str_re.search(line)
        if am:
            cur_enum[1] = am.group(1).strip()
        continue

    if cur_member:
        am = attr_str_re.search(line)
        if am:
            cur_member[1] = am.group(1).strip()
            continue
        mm = attr_mloc_re.search(line)
        if mm:
            cur_member[2] = int(mm.group(1), 16) if mm.group(1) else int(mm.group(2))
            continue
        continue

    if cls_stack:
        top = cls_stack[-1]
        if top[1] is None:
            am = attr_str_re.search(line)
            if am:
                top[1] = am.group(1).strip()
                continue
        bm = attr_bsize_re.search(line)
        if bm:
            top[2] = int(bm.group(1))
            continue
        if attr_decl_re.search(line):
            top[4] = True
            continue

flush_enum()
while cls_stack:
    flush_top_cls()
proc.wait()

print("[3/3] Writing extracted reference files...")
(OUT_DIR / "source_files.txt").write_text("\n".join(sorted(source_files)) + "\n", encoding="utf-8")

with open(OUT_DIR / "enums.txt", "w", encoding="utf-8") as f:
    for ename in sorted(enums.keys()):
        f.write(f"enum {ename} {{\n")
        for iname, ival in enums[ename]:
            f.write(f"    {iname} = {ival}, // 0x{ival & 0xFFFFFFFF:X}\n")
        f.write("};\n\n")

with open(OUT_DIR / "classes.txt", "w", encoding="utf-8") as f:
    for cname in sorted(classes.keys()):
        csize, members = classes[cname]
        f.write(f"class {cname} // x64 sizeof=0x{csize:X} ({csize})\n{{\n")
        for moff, mname in members:
            if moff >= 0:
                f.write(f"    +0x{moff:04X}  {mname}\n")
            else:
                f.write(f"    static  {mname}\n")
        f.write("};\n\n")

print(f"DONE! source_files={len(source_files)}, enums={len(enums)}, classes={len(classes)}, symbols={len(sym_lines)}")
