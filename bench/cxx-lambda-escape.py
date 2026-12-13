#!/usr/bin/env python3
"""
bench/cxx-lambda-escape.py: no lambda that captures by reference outlives its scope.

Rule 15 of doc/RESEARCH-cxx-style.md.  clang's own warnings see a closure
returned directly, not one a template keeps, so clang-query matches on the
instantiated types (src/frontend/cplusplus/lambda-escape.query) over every
file of the C++ front end: a member, a static, placement new, a cast to
void * or char *, or a return of a closure that captures by reference.

Not seen: a captured `this` (a pointer field, as a pointer captured by value);
a closure two by-value captures deep; a member of a union or a base of a type
that is not a class; a reference capture of something that dies or moves while
the lambda lives (an element of a growing array).

  bench/cxx-lambda-escape.py [-j N] [--generated DIR] [--require] [--selftest] [FILE...]
                                                  exit 1 if any use is found
"""
import argparse
import concurrent.futures
import os
import re
import shutil
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FRONT = os.path.join(ROOT, "src", "frontend", "cplusplus")
QUERY = os.path.join(FRONT, "lambda-escape.query")
CASES = os.path.join(ROOT, "src", "test", "cxx", "lambda-escape", "cases.cpp")

FLAGS = ["-x", "c++", "-std=gnu++23", "-fno-exceptions", "-fno-rtti",
         "-D_GNU_SOURCE", "-I" + os.path.join(ROOT, "src", "include"),
         "-I" + os.path.join(ROOT, "src", "include", "host-posix"),
         '-DVCC_INCDIR="/x"', "-w"]


def find_query():
    for name in ("clang-query", "clang-query-23"):
        path = shutil.which(name) or shutil.which(name, path="/usr/lib/llvm-23/bin")
        if path:
            return path
    return None


def query(tool, path, flags):
    """(findings as {(file, line, kind)}, error text or None)"""
    run = subprocess.run([tool, "-f", QUERY, path, "--"] + flags,
                         capture_output=True, text=True)
    errors = [l for l in run.stderr.splitlines() if "error" in l.lower()]
    if run.returncode or errors:
        return set(), "\n".join(errors[:5]) or run.stderr[:500]
    found = set()
    for m in re.finditer(r'^(.+?):(\d+):\d+: note: "(\w+)" binds here$', run.stdout, re.M):
        found.add((os.path.realpath(m.group(1)), int(m.group(2)), m.group(3)))
    return found, None


def selftest(tool):
    want = set()
    with open(CASES) as f:
        for number, line in enumerate(f, 1):
            m = re.search(r"// escapes: (\w+)$", line)
            if m:
                want.add((os.path.realpath(CASES), number, m.group(1)))
    found, error = query(tool, CASES, ["-x", "c++", "-std=gnu++23", "-nostdinc++", "-w"])
    if error:
        print(error)
        return 1
    for what, items in (("missed", want - found), ("not expected", found - want)):
        for _, line, kind in sorted(items):
            print("cases.cpp:%d: %s: %s" % (line, what, kind))
    print("cxx-lambda-escape selftest: %d cases, %s" % (len(want), "ok" if want == found else "FAIL"))
    return 0 if want == found else 1


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("-j", type=int, default=os.cpu_count())
    ap.add_argument("--generated", help="the build's generated/include directory")
    ap.add_argument("--require", action="store_true", help="fail without clang-query")
    ap.add_argument("--selftest", action="store_true", help="only the cases")
    ap.add_argument("files", nargs="*")
    args = ap.parse_args()
    tool = find_query()
    if not tool:
        print("cxx-lambda-escape: %s (no clang-query)" % ("FAIL" if args.require else "skipped"))
        return 1 if args.require else 0
    if args.selftest:
        return selftest(tool)
    generated = args.generated
    if not generated:
        for build in ("build/linux/src", "build/src"):
            candidate = os.path.join(ROOT, build, "generated", "include")
            if os.path.isdir(candidate):
                generated = candidate
                break
    if not generated:
        print("cxx-lambda-escape: no generated headers (cmake --build --preset vcc, or --generated)")
        return 1
    paths = args.files
    if not paths:
        # (walked, not git ls-files: CI's checkout is an archive without .git)
        paths = sorted(os.path.join(d, n) for d, _, names in os.walk(FRONT)
                       for n in names if n.endswith(".cpp"))
    flags = FLAGS + ["-I" + os.path.abspath(generated)]
    found, broken = set(), 0
    with concurrent.futures.ThreadPoolExecutor(args.j) as pool:
        for path, (items, error) in zip(paths, pool.map(
                lambda p: query(tool, os.path.abspath(p), flags), paths)):
            found |= items
            if error:
                broken += 1
                print("%s: does not parse:\n%s" % (path, error))
    for path, line, kind in sorted(found):
        print("%s:%d: a lambda that captures by reference escapes (%s)"
              % (os.path.relpath(path, ROOT), line, kind))
    print("cxx-lambda-escape: %d files, %d finding(s)" % (len(paths), len(found)))
    return 1 if found or broken else 0


if __name__ == "__main__":
    sys.exit(main())
