#!/usr/bin/env python3
"""nullptr in the C++ front end, counted per file against a baseline.

Absence is optional<T> or optional<T &> (optional.h), an empty run is
checked_span (owned.h).  nullptr stays in the containers themselves, in
lower/ (the C AST builder's interface), in codegen/ (the VIR builder's,
include/codegen/gen.h, which replaces it), in driver/ (the C driver's), and
where it names the null pointer type (std_nullptr_t, decltype(nullptr)).
Elsewhere a file may not gain one.

  bench/cxx-nullptr.py            counts per file
  bench/cxx-nullptr.py --check    exit 1 when a file is above the baseline,
                                  or below it (then --bless, with the fix)
  bench/cxx-nullptr.py --bless    rewrite bench/cxx-nullptr.baseline
"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BASELINE = os.path.join(ROOT, "bench", "cxx-nullptr.baseline")
ALLOWED = (
    "src/frontend/cplusplus/lower/",
    "src/frontend/cplusplus/vir-build/",
    "src/frontend/cplusplus/driver/",
    "src/include/frontend/cplusplus/owned.h",
    "src/include/frontend/cplusplus/stable-array.h",
    "src/include/frontend/cplusplus/optional.h",
)
TYPE_USE = re.compile(r"decltype\(nullptr\)|nullptr_t")
COMMENT = re.compile(r"^\s*(/\*|\*|//)")


def counts():
    # (walked, not git ls-files: CI's container checkout is not a git
    # repository it may read)
    files = []
    for top in ("src/frontend/cplusplus", "src/include/frontend/cplusplus"):
        for d, _, names in os.walk(os.path.join(ROOT, top)):
            files += [os.path.relpath(os.path.join(d, n), ROOT) for n in names
                      if n.endswith((".cpp", ".h", ".inc"))]
    files.sort()
    result = {}
    for f in files:
        if f.endswith(".inc") or f.startswith(ALLOWED):
            continue
        n = 0
        with open(os.path.join(ROOT, f), encoding="utf-8") as fh:
            for line in fh:
                if "nullptr" not in line or COMMENT.match(line):
                    continue
                n += len(re.findall(r"\bnullptr\b", TYPE_USE.sub("", line)))
        if n:
            result[f] = n
    return result


def read_baseline():
    base = {}
    if os.path.exists(BASELINE):
        for line in open(BASELINE, encoding="utf-8"):
            if line.strip() and not line.startswith("#"):
                n, f = line.split()
                base[f] = int(n)
    return base


def main():
    now = counts()
    if "--bless" in sys.argv:
        with open(BASELINE, "w", encoding="utf-8") as out:
            out.write("# bench/cxx-nullptr.py --bless: nullptr per file\n")
            for f in sorted(now):
                out.write(f"{now[f]} {f}\n")
        print(f"cxx-nullptr: {sum(now.values())} in {len(now)} files blessed")
        return 0
    if "--check" not in sys.argv:
        for f, n in sorted(now.items(), key=lambda x: -x[1]):
            print(f"{n:5} {f}")
        print(f"cxx-nullptr: {sum(now.values())}")
        return 0
    base = read_baseline()
    bad = 0
    for f in sorted(set(now) | set(base)):
        a, b = now.get(f, 0), base.get(f, 0)
        if a > b:
            print(f"{f}: {a} nullptr, baseline {b}: use optional or checked_span")
            bad = 1
        elif a < b:
            print(f"{f}: {a} nullptr, baseline {b}: run --bless with the fix")
            bad = 1
    print(f"cxx-nullptr: {sum(now.values())}, baseline {sum(base.values())}")
    return bad


sys.exit(main())
