#!/usr/bin/env python3
"""Deep expression shapes in the C++ front end: a long operator chain, comma
chain, ?: chain, parentheses and braces nested far past any limit end in a
diagnostic (or compile) quickly, never a crash (doc/REVIEW-cxx-codegen.md
defect 2).  Usage: bench/cxx-deep.py [--bin-dir DIR] [-n TERMS]"""
import argparse, os, subprocess, sys, tempfile, time

def shapes(n):
    yield "chain", "int x = " + "+".join(["1"] * n) + ";", None
    yield "comma", "int x = (" + ",".join(["1"] * n) + ");", None
    yield "cond", "int x = " + "1?" * n + "1" + ":1" * n + ";", None
    yield "paren", "int x = " + "(" * n + "1" + ")" * n + ";", None
    yield "braces", "int x = " + "{" * n + "1" + "}" * n + ";", None
    yield "small-chain", "int x = " + "+".join(["1"] * 3000) + ";", 0

def main():
    ap = argparse.ArgumentParser()
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    ap.add_argument("--bin-dir", default=os.path.join(root, "build/linux/src"))
    ap.add_argument("-n", type=int, default=1000000)
    ap.add_argument("--seconds", type=float, default=5.0)
    a = ap.parse_args()
    vpp = os.path.join(a.bin_dir, "vpp")
    bad = 0
    with tempfile.TemporaryDirectory() as d:
        for name, text, want in shapes(a.n):
            f = os.path.join(d, name + ".cpp")
            open(f, "w").write(text + "\n")
            t = time.time()
            try:
                rc = subprocess.run([vpp, "-x", "c++", "-c", f, "-o", f + ".o"],
                                    capture_output=True, text=True,
                                    timeout=a.seconds).returncode
            except subprocess.TimeoutExpired:
                rc = -1  # a hang fails the shape; the others still run
            dt = time.time() - t
            ok = rc in (0, 1) and dt < a.seconds
            if want is not None:
                ok = ok and rc == want
            print("%-12s rc=%d %.2fs %s" % (name, rc, dt, "ok" if ok else "FAIL"))
            bad += not ok
    return 1 if bad else 0

sys.exit(main())
