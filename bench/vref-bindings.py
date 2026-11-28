#!/usr/bin/env python3
"""vpp -fcxx-dump=bindings (what vref reads of the C++ front end) on
src/test/vref/bindings/*.cpp against the .bindings snapshot beside each:
every identifier token with its role and its entity's key (<1 s).
--bless rewrites the snapshots (review the diff)."""

import argparse
from pathlib import Path
import subprocess
import sys

from hostenv import BUILD

ROOT = Path(__file__).resolve().parent.parent
CASES = ROOT / "src/test/vref/bindings"

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--bin-dir", type=Path, default=BUILD)
parser.add_argument("--bless", action="store_true")
args = parser.parse_args()
vpp = (Path(args.bin_dir) / "vpp").resolve()
failed = 0
cases = sorted(CASES.glob("*.cpp"))
for case in cases:
    result = subprocess.run(
        [vpp, "-x", "c++", "-std=c++20", "-fsyntax-only", "-fcxx-dump=bindings", case.name],
        cwd=CASES,
        capture_output=True,
        text=True,
    )
    if result.returncode or result.stderr:
        print(f"FAIL {case.name}: vpp: {result.stderr.strip()}")
        failed += 1
        continue
    got = result.stdout
    snapshot = case.with_suffix(".bindings")
    if args.bless:
        snapshot.write_text(got)
        continue
    want = snapshot.read_text() if snapshot.exists() else ""
    if got != want:
        print(f"FAIL {case.name}: bindings differ from {snapshot.name} (--bless to accept)")
        import difflib

        sys.stdout.writelines(
            difflib.unified_diff(want.splitlines(True), got.splitlines(True), "want", "got", n=1)
        )
        failed += 1
print(f"vref-bindings: {len(cases) - failed} passed, {failed} failed")
sys.exit(1 if failed else 0)
