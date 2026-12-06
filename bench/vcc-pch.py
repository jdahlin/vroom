#!/usr/bin/env python3
"""Precompiled headers (doc/PLAN-pch.md P1): vpp's recipe PCH against clang's
command line and messages.  Each case builds a PCH with vpp, uses it, and
checks status and the first error line; clang's text is the expectation
(`--clang` runs the same cases through clang to show it).  <2 s."""
import os, subprocess, sys, tempfile, shutil, argparse

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CASES = os.path.join(ROOT, "src/test/pch")


def run(cmd, cwd):
    r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True)
    return r.returncode, r.stderr


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--bin-dir", default=os.path.join(ROOT, "build/linux/src"))
    ap.add_argument("--clang", action="store_true")
    a = ap.parse_args()
    vpp = [os.path.join(a.bin_dir, "vpp")]
    if a.clang:
        vpp = ["clang"]
    d = tempfile.mkdtemp()
    for f in os.listdir(CASES):
        shutil.copy(os.path.join(CASES, f), d)
    fails = []

    def case(name, cmd, want_rc, want_text=None):
        rc, err = run(cmd, d)
        ok = (rc == 0) == (want_rc == 0)
        if want_text and want_text not in err.replace(d, "D"):
            ok = False
        if not ok:
            fails.append(name)
            print("FAIL", name, rc, err.replace(d, "D")[:400])
        else:
            print("ok  ", name)

    mk = lambda *x: vpp + ["-x", "c-header", "a.h", "-o", "a.pch"] + list(x)
    case("build", mk(), 0)
    case("use", vpp + ["-include-pch", "a.pch", "-c", "usepch.c", "-o", "u.o"], 0)
    case("opt level", vpp + ["-include-pch", "a.pch", "-O2", "-c", "usepch.c", "-o", "u.o"], 1,
         "OptimizationLevel differs in precompiled file 'D/a.pch' vs. current file")
    case("extra -D", vpp + ["-include-pch", "a.pch", "-DX=1", "-c", "usepch.c", "-o", "u.o"], 0)
    run(vpp + ["-x", "c-header", "-DM=1", "a.h", "-o", "m.pch"], d)
    case("macro differs", vpp + ["-include-pch", "m.pch", "-DM=2", "-c", "usepch.c", "-o", "u.o"], 1,
         "definition of macro 'M' differs between the precompiled file 'D/m.pch' ('1') and the command line ('2')")
    case("missing", vpp + ["-include-pch", "nope.pch", "-c", "usepch.c", "-o", "u.o"], 1,
         "fatal error: PCH file")
    case("not a pch", vpp + ["-include-pch", "a.h", "-c", "usepch.c", "-o", "u.o"], 1,
         "error: input is not a PCH file: 'D/a.h'")
    run(vpp + ["-x", "c++-header", "-std=c++17", "b.hh", "-o", "b.pch"], d)
    case("lang differs", vpp + ["-std=c++20", "-include-pch", "b.pch", "-c", "useb.cc", "-o", "u.o"], 1,
         "C++20 was disabled in precompiled file 'D/b.pch' but is currently enabled")
    case("c++ use", vpp + ["-std=c++17", "-include-pch", "b.pch", "-c", "useb.cc", "-o", "u.o"], 0)
    os.utime(os.path.join(d, "a.h"), (1, 1))
    case("stale", vpp + ["-include-pch", "a.pch", "-c", "usepch.c", "-o", "u.o"], 1,
         "has been modified since the precompiled header 'D/a.pch' was built")
    # implicit: F.gch beside the first -include; a later -include warns
    os.utime(os.path.join(d, "a.h"), None)
    run(vpp + ["-x", "c-header", "a.h", "-o", "a.h.gch"], d)
    case("implicit", vpp + ["-include", "a.h", "-c", "usepch.c", "-o", "u.o"], 0)
    case("not first", vpp + ["-include", "two.h", "-include", "a.h", "-c", "usepch.c", "-o", "u.o"], 0,
         "precompiled header 'a.h.gch' was ignored because '-include a.h' is not first '-include'")
    # input validation by content: -fpch-validate-input-files-content
    run(vpp + ["-x", "c-header", "-fpch-validate-input-files-content", "a.h", "-o", "c.pch"], d)
    os.utime(os.path.join(d, "a.h"), (5, 5))
    case("content same", vpp + ["-include-pch", "c.pch", "-c", "usepch.c", "-o", "u.o"], 0)
    # chained: a PCH built on a PCH
    os.utime(os.path.join(d, "a.h"), None)
    run(vpp + ["-x", "c-header", "a.h", "-o", "p1.pch"], d)
    run(vpp + ["-x", "c-header", "-include-pch", "p1.pch", "two.h", "-o", "p2.pch"], d)
    case("chained", vpp + ["-include-pch", "p2.pch", "-c", "usetwo.c", "-o", "u.o"], 0)
    # a truncated recipe never crashes
    data = open(os.path.join(d, "p2.pch"), "rb").read()
    for n in range(0, len(data), max(1, len(data) // 60)):
        open(os.path.join(d, "t.pch"), "wb").write(data[:n])
        rc, err = run(vpp + ["-include-pch", "t.pch", "-c", "usepch.c", "-o", "u.o"], d)
        if rc < 0 or rc > 2:
            fails.append("truncated %d" % n)
            print("FAIL truncated", n, rc, d)
            keep = True
    if not locals().get("keep"):
        shutil.rmtree(d)
    print("%d failed" % len(fails))
    sys.exit(1 if fails else 0)


main()
