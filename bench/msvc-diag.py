#!/usr/bin/env python3
"""msvc-diag.py: vpp's diagnostics snapshots (src/test/diag/*.stderr), without clang, for the MSVC-built vpp.

  bench/msvc-diag.py [-j N] [--vpp P] [PATTERN]

The flags are bench/vcc-diag.py's; a case passes when vpp's stderr equals its snapshot
(line endings aside).  Used on Windows, where clang is not there for vcc-diag.py's other layers.
"""
import argparse, os, re, subprocess, sys
from concurrent.futures import ThreadPoolExecutor

R = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
D = os.path.join(R, "src", "test", "diag")
FL = ["--target=aarch64-linux-gnu", "-fsyntax-only", "-fno-color-diagnostics"]


def one(vpp, name):
    src = open(os.path.join(D, name), errors="replace").read()
    fl = FL
    if re.search(r"/\*\s*diag-mode:\s*-c\s*\*/", src):
        fl = [f for f in FL if f != "-fsyntax-only"] + ["-c", "-o", os.devnull]
    for tag in ("diag-flags", "diag-vpp-flags"):
        m = re.search(r"/\*\s*" + tag + r":\s*(.*?)\s*\*/", src)
        if m:
            fl = fl + m.group(1).split()
    p = subprocess.run([vpp] + fl + [name], cwd=D, capture_output=True, timeout=60)
    got = p.stderr.decode(errors="replace").replace("\r\n", "\n")
    want = open(os.path.join(D, name + ".stderr"), errors="replace").read().replace("\r\n", "\n")
    if got != want and os.environ.get("MSVC_DIAG_V"):
        import difflib
        sys.stdout.write("".join(difflib.unified_diff(want.splitlines(1), got.splitlines(1), "want", "got", n=0)))
    return name, got == want


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("-j", type=int, default=4)
    ap.add_argument("--vpp", default=os.path.join(R, "build", "linux", "src", "vpp"))
    ap.add_argument("pat", nargs="?")
    a = ap.parse_args()
    names = sorted(f[:-7] for f in os.listdir(D) if f.endswith(".stderr")
                   and (not a.pat or re.search(a.pat, f)))
    with ThreadPoolExecutor(a.j) as ex:
        res = list(ex.map(lambda n: one(a.vpp, n), names))
    bad = [n for n, ok in res if not ok]
    for n in bad:
        print("FAIL", n)
    print(f"msvc-diag: {len(res) - len(bad)}/{len(res)} match their snapshots")
    return 1 if bad else 0


sys.exit(main())
