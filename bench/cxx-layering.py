#!/usr/bin/env python3
"""The C++ front end's parse and sema halves stay apart.

Semantic analysis is in src/frontend/cplusplus/sema/ (sema/CLAUSE/NAME.cpp
the analysis half of parser/CLAUSE/NAME.cpp); parser/ and the phases
before it (lexer/, preprocessor/) are the parser and
may not include the analysis' headers (frontend/cplusplus/sema.h,
frontend/cplusplus/sema/*.h).  A parser file that needs an answer only
analysis has asks through a VPRIV function declared in
cplusplus-internal.h, defined in sema/.

The unit layer (emit/) and the ABI's data (abi/) never include the old C-AST
lowering (lower/, frontend/cplusplus/lower*): they are what remains when it
is deleted (doc/PLAN-cxx-emit.md, U5).

  bench/cxx-layering.py     exit 1 when a parser file includes sema, or an
                            emit/ or abi/ file includes lower/
"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FRONTEND = os.path.join(ROOT, "src", "frontend", "cplusplus")
PARSER = ("parser", "intro", "lexer", "preprocessor")
SEMA_INCLUDE = re.compile(
    r'^\s*#\s*include\s*"(frontend/cplusplus/sema(\.h|/[^"]*)|[./]*sema/[^"]*)"')


LOWER_INCLUDE = re.compile(
    r'^\s*#\s*include\s*[<"]([^">]*/)?(lower/[^">]*|lower\.h)[">]')
KEEP_APART = ("emit", "abi")


def _unreadable(error):
    sys.exit(f"cxx-layering: cannot read {error.filename}: {error.strerror}")


def lowering_includes():
    """(files, violations) of emit/ and abi/ including lower/"""
    files = bad = 0
    for top in KEEP_APART:
        root = os.path.join(FRONTEND, top)
        if not os.path.isdir(root):
            sys.exit(f"cxx-layering: {os.path.relpath(root, ROOT)} is not a directory: "
                     "the check would pass on an empty scan")
        for d, _, names in os.walk(root, onerror=_unreadable):
            for n in sorted(names):
                if not n.endswith((".cpp", ".h", ".inc")):
                    continue
                path = os.path.join(d, n)
                files += 1
                with open(path, encoding="utf-8") as f:
                    for line_number, line in enumerate(f, 1):
                        if LOWER_INCLUDE.match(line):
                            print(f"{os.path.relpath(path, ROOT)}:{line_number}: "
                                  "includes the C-AST lowering (lower/), "
                                  "which is deleted at U6")
                            bad += 1
    return files, bad


def main():
    bad = 0
    files = 0
    for top in PARSER:
        # (walked, not git ls-files: CI's container checkout is not a git
        # repository it may read)
        for d, _, names in os.walk(os.path.join(FRONTEND, top)):
            for n in sorted(names):
                if not n.endswith((".cpp", ".h", ".inc")):
                    continue
                path = os.path.join(d, n)
                files += 1
                with open(path, encoding="utf-8") as f:
                    for line_number, line in enumerate(f, 1):
                        if SEMA_INCLUDE.match(line):
                            print(f"{os.path.relpath(path, ROOT)}:{line_number}: "
                                  "a parser file includes semantic analysis "
                                  "(move the code to sema/, or ask through "
                                  "cplusplus-internal.h)")
                            bad += 1
    kept, lowered = lowering_includes()
    print(f"cxx-layering: {files} parser files, {bad} include(s) of sema; "
          f"{kept} emit/abi files, {lowered} include(s) of lower/")
    return 1 if bad or lowered else 0


if __name__ == "__main__":
    sys.exit(main())
