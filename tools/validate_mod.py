#!/usr/bin/env python3
"""
ProjectWMD Mod Validator
Validates mod.json schema, settings, rich descriptions, and optional mod.lua presence/syntax.
Usage: python3 tools/validate_mod.py [mods/<mod_dir> ...]
"""
import json
import shutil
import subprocess
import sys
from pathlib import Path


def validate_mod_dir(mod_dir: Path) -> list[str]:
    errors: list[str] = []
    manifest = mod_dir / "mod.json"
    if not manifest.is_file():
        return [f"{mod_dir}: missing mod.json"]

    try:
        data = json.loads(manifest.read_text("utf-8"))
    except Exception as exc:
        return [f"{manifest}: invalid JSON ({exc})"]

    for req in ("id", "name", "version", "author", "type", "description"):
        if not isinstance(data.get(req), str) or not data[req].strip():
            errors.append(f"{manifest}: missing or empty string field '{req}'")

    settings = data.get("settings", [])
    if not isinstance(settings, list):
        errors.append(f"{manifest}: 'settings' must be a list")
    else:
        if len(settings) > 32:
            errors.append(f"{manifest}: too many settings ({len(settings)} > 32)")
        seen_keys: set[str] = set()
        for idx, st in enumerate(settings):
            if not isinstance(st, dict):
                errors.append(f"{manifest}: setting[{idx}] must be an object")
                continue
            key = st.get("key", "")
            stype = st.get("type", "bool")
            if not key:
                errors.append(f"{manifest}: setting[{idx}] missing 'key'")
            elif key in seen_keys:
                errors.append(f"{manifest}: duplicate setting key '{key}'")
            seen_keys.add(key)
            if stype not in ("bool", "choice"):
                errors.append(f"{manifest}: setting '{key}' invalid type '{stype}'")
            if stype == "choice":
                opts = st.get("options", [])
                if not isinstance(opts, list) or not opts:
                    errors.append(f"{manifest}: choice setting '{key}' needs non-empty 'options'")
                elif st.get("default") not in opts:
                    errors.append(f"{manifest}: choice setting '{key}' default '{st.get('default')}' not in options")

    lua_file = mod_dir / "mod.lua"
    if lua_file.is_file():
        luac = shutil.which("luac") or shutil.which("luac5.4")
        if luac:
            res = subprocess.run([luac, "-p", str(lua_file)], capture_output=True, text=True)
            if res.returncode != 0:
                errors.append(f"{lua_file}: Lua syntax error: {res.stderr.strip()}")

    return errors


def main() -> int:
    args = sys.argv[1:]
    if not args:
        mods_root = Path("/home/mtdev/ProjectWMD/mods")
        targets = sorted(p for p in mods_root.iterdir() if p.is_dir() and (p / "mod.json").is_file())
    else:
        targets = [Path(a) for a in args]

    total_errors = 0
    for t in targets:
        errs = validate_mod_dir(t)
        if errs:
            for e in errs:
                print(f"FAIL: {e}")
            total_errors += len(errs)
        else:
            has_lua = (t / "mod.lua").is_file()
            print(f"OK:   {t.name} (mod.json{' + mod.lua' if has_lua else ''})")

    return 1 if total_errors else 0


if __name__ == "__main__":
    raise SystemExit(main())
