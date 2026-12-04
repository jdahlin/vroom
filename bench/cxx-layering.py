#!/usr/bin/env python3
"""The C++ front end's parse and sema halves stay apart.

Semantic analysis is in src/frontend/cplusplus/sema/ (sema/CLAUSE/NAME.cpp
the analysis half of CLAUSE/NAME.cpp); the clause directories, ext/ and
the phases before them (lexer/, preprocessor/, parse/) are the parser and
may not include the analysis' headers (frontend/cplusplus/sema.h,
frontend/cplusplus/sema/*.h).  A parser file that needs an answer only
analysis has asks through a VPRIV function declared in
cplusplus-internal.h, defined in sema/.

  bench/cxx-layering.py     exit 1 when a parser file includes sema
"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FRONTEND = os.path.join(ROOT, "src", "frontend", "cplusplus")
PARSER = ("basic", "class", "declaration", "exception", "expression", "ext",
          "intro", "lexer", "module", "overload", "parse", "preprocessor",
          "statement", "template")
SEMA_INCLUDE = re.compile(
    r'^\s*#\s*include\s*"(frontend/cplusplus/sema(\.h|/[^"]*)|[./]*sema/[^"]*)"')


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
    print(f"cxx-layering: {files} parser files, {bad} include(s) of sema")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
