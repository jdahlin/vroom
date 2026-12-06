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
    # review findings of PR #1000 (doc/PLAN-pch.md): each is clang's answer
    run(vpp + ["-x", "c++-header", "-x", "c++", "-c", "ok.cc", "-o", "x.o"], d)
    case("-x header then -x c++ compiles", vpp + ["-x", "c++-header", "-x", "c++", "-c", "ok.cc", "-o", "x.o"], 0)
    if not a.clang:
        case("no recipe from a compile", ["sh", "-c", "head -c 8 x.o | grep -qv VCCPCH && echo ok >&2"], 0, "ok")
    # the macros a command line ends up with, not its lines
    run(vpp + ["-x", "c-header", "-DMODE=1", "-UMODE", "-DMODE=2", "a.h", "-o", "hm.pch"], d)
    case("recipe -D -U -D, unit -D", vpp + ["-DMODE=2", "-include-pch", "hm.pch", "-c", "usemode.c", "-o", "u.o"], 0)
    case("recipe -D -U -D, unit differs", vpp + ["-DMODE=3", "-include-pch", "hm.pch", "-c", "usemode.c", "-o", "u.o"], 1,
         "definition of macro 'MODE' differs between the precompiled file 'D/hm.pch' ('2') and the command line ('3')")
    # the C replay has the recipe's -D
    run(vpp + ["-x", "c-header", "-DMODE=1", "a.h", "-o", "hv.pch"], d)
    case("C replay has the recipe's -D", vpp + ["-include-pch", "hv.pch", "-c", "usemode.c", "-o", "u.o"], 0)
    # -fpic against -fPIC
    run(vpp + ["-x", "c-header", "-fpic", "a.h", "-o", "pic.pch"], d)
    case("pic level", vpp + ["-fPIC", "-include-pch", "pic.pch", "-c", "usepch.c", "-o", "u.o"], 1,
         "__PIC__ level differs in precompiled file 'D/pic.pch' vs. current file")
    case("pic level same", vpp + ["-fpic", "-include-pch", "pic.pch", "-c", "usepch.c", "-o", "u.o"], 0)
    # -ignore-pch for a C++ unit: the PCH is not used (twice is not declared)
    run(vpp + ["-std=c++17", "-x", "c++-header", "b.hh", "-o", "ig.pch"], d)
    case("-ignore-pch", vpp + ["-std=c++17", "-ignore-pch", "-include-pch", "ig.pch", "-c", "useb.cc", "-o", "u.o"], 1,
         "undeclared identifier")
    case("-include-pch with the same unit", vpp + ["-std=c++17", "-include-pch", "ig.pch", "-c", "useb.cc", "-o", "u.o"], 0)
    # the unit's -U -D of a macro the recipe has: its end state, not its lines
    run(vpp + ["-std=c++17", "-x", "c++-header", "-DM=1", "b.hh", "-o", "md.pch"], d)
    open(os.path.join(d, "usem.cc"), "w").write("#ifndef M\n#error M is not defined\n#endif\nint fm(){return M;}\n")
    case("unit -UM -DM=1 after recipe -DM=1", vpp + ["-std=c++17", "-UM", "-DM=1", "-include-pch", "md.pch", "-c", "usem.cc", "-o", "u.o"], 0)
    case("unit -DM=1 -UM after recipe -DM=1", vpp + ["-std=c++17", "-DM=1", "-UM", "-include-pch", "md.pch", "-c", "usem.cc", "-o", "u.o"], 1,
         "differs")
    # -imacros, and joined -includeX / -imacrosX, in the recipe
    run(vpp + ["-std=c++17", "-x", "c++-header", "-imacros", "defs.h", "km.hh", "-o", "km.pch"], d)
    case("-imacros recipe", vpp + ["-std=c++17", "-include-pch", "km.pch", "-c", "usekm.cc", "-o", "u.o"], 0)
    run(vpp + ["-std=c++17", "-x", "c++-header", "-includeb.hh", "c2.hh", "-o", "j.pch"], d)
    case("joined -includeX recipe", vpp + ["-std=c++17", "-include-pch", "j.pch", "-c", "usec2.cc", "-o", "u.o"], 0)
    r = open(os.path.join(d, "j.pch")).read()
    if "arg -include" in r:
        fails.append("joined -include in arguments")
        print("FAIL joined -include is an arg line")
    # the recipe's end line is required: a recipe cut after its inputs is not one
    data = open(os.path.join(d, "b.pch"), "rb").read()
    open(os.path.join(d, "noend.pch"), "wb").write(data.replace(b"end\n", b""))
    case("recipe without end", vpp + ["-std=c++17", "-include-pch", "noend.pch", "-c", "useb.cc", "-o", "u.o"], 1,
         "is not a PCH file")
    # a very long include text is refused, not dropped
    long = "".join('#include "two.h"\n' for _ in range(500))
    open(os.path.join(d, "many.pch"), "w").write(data.decode().replace(
        "header ", "parent %d\n%sheader " % (len(long), long), 1))
    case("parents too long", vpp + ["-std=c++17", "-include-pch", "many.pch", "-c", "useb.cc", "-o", "u.o"], 1,
         "too long")
    # relative names under another directory: the recipe names absolute files
    sub = os.path.join(d, "sub")
    os.makedirs(sub, exist_ok=True)
    shutil.copy(os.path.join(d, "b.hh"), sub)
    run(vpp + ["-std=c++17", "-x", "c++-header", "b.hh", "-o", "rel.pch"], sub)
    rec = open(os.path.join(sub, "rel.pch")).read()
    if "header " + sub not in rec.replace("/private", ""):
        fails.append("relative header not resolved")
        print("FAIL recipe header is not absolute:", rec[:200])
    # -Werror applies to the unit's own #warning after a prefix that had one
    open(os.path.join(d, "w.hh"), "w").write("#warning in the prefix\ntemplate<class T> T twice(T x){return x+x;}\n")
    run(vpp + ["-std=c++17", "-x", "c++-header", "w.hh", "-o", "w.pch"], d)
    open(os.path.join(d, "warnme.cc"), "w").write("#warning in the unit\nint z;\n")
    case("#warning after a prefix", vpp + ["-std=c++17", "-include-pch", "w.pch", "-c", "warnme.cc", "-o", "u.o"], 0, "warning")
    case("-Werror after a prefix", vpp + ["-std=c++17", "-Werror", "-include-pch", "w.pch", "-c", "warnme.cc", "-o", "u.o"], 1,
         "error: in the unit")
    # an #error in the prefix (the header changed, same size, under -fno-validate-pch) fails the unit
    shutil.copy(os.path.join(d, "b.hh"), os.path.join(d, "e.hh"))
    run(vpp + ["-std=c++17", "-x", "c++-header", "e.hh", "-o", "e.pch"], d)
    size = os.path.getsize(os.path.join(d, "e.hh"))
    text = "#error the prefix fails\n"
    open(os.path.join(d, "e.hh"), "w").write(text + " " * (size - len(text) - 1) + "\n")
    case("#error in the prefix", vpp + ["-std=c++17", "-fno-validate-pch", "-include-pch", "e.pch", "-c", "ok.cc", "-o", "u.o"], 1,
         "the prefix fails")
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
