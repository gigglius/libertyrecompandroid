#!/usr/bin/env python3
"""Check that every cvar documented in gta4_hack_registry.h is defined.

The registry is deliberately explicit: safe mode must never silently refer to
a misspelled or removed cvar. Scan the GTA4 recomp sources and the SDK's
hand-written sources for REXCVAR_DEFINE_* declarations.
"""
from pathlib import Path
import re
import sys

HERE = Path(__file__).resolve()
GTA4 = HERE.parent.parent
SDK = GTA4.parent
REGISTRY = GTA4 / "src" / "gta4_hack_registry.h"
SOURCE_ROOTS = (GTA4 / "src", SDK / "src", SDK / "include")
SUFFIXES = {".c", ".cc", ".cpp", ".h", ".hpp", ".inc"}
ENTRY = re.compile(r'\{\s*"([A-Za-z_][A-Za-z0-9_]*)"\s*,\s*Kind::')
DEFINE = re.compile(r'\bREXCVAR_DEFINE_[A-Za-z0-9_]+\s*\(\s*([A-Za-z_][A-Za-z0-9_]*)')

def main():
    if not REGISTRY.is_file():
        print(f"missing hack registry: {REGISTRY}", file=sys.stderr)
        return 2
    registered = set(ENTRY.findall(REGISTRY.read_text(encoding="utf-8")))
    defined = set()
    for root in SOURCE_ROOTS:
        if not root.is_dir():
            continue
        for path in root.rglob("*"):
            if path.suffix not in SUFFIXES or "thirdparty" in path.parts or "generated" in path.parts:
                continue
            try:
                defined.update(DEFINE.findall(path.read_text(encoding="utf-8", errors="ignore")))
            except OSError as exc:
                print(f"cannot read {path}: {exc}", file=sys.stderr)
                return 2
    missing = sorted(registered - defined)
    if missing:
        print("registry entries without a REXCVAR_DEFINE_* declaration:")
        for name in missing:
            print(f"  {name}")
        return 1
    print(f"hack registry check passed: {len(registered)} entries have definitions")
    return 0

if __name__ == "__main__":
    raise SystemExit(main())
