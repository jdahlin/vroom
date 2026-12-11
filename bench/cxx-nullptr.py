#!/usr/bin/env python3
"""No nullptr in the C++ front end.

Absence is Optional<T> or Optional<T &> (optional.h), an empty run is
CheckedSpan (owned.h), an absent string is "".  nullptr stays only in the
containers themselves and where it names the null pointer type
(std_nullptr_t, decltype(nullptr)).  Generated .inc files count too.

  bench/cxx-nullptr.py            list every nullptr
  bench/cxx-nullptr.py --check    the same, exit 1 if there is one
"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ALLOWED = (
    "src/include/frontend/cplusplus/owned.h",
    "src/include/frontend/cplusplus/stable-array.h",
    "src/include/frontend/cplusplus/optional.h",
)
TYPE_USE = re.compile(r"decltype\(nullptr\)|nullptr_t")


def uses():
    # (walked, not git ls-files: CI's container checkout is not a git
    # repository it may read)
    files = []
    for top in ("src/frontend/cplusplus", "src/include/frontend/cplusplus"):
        for d, _, names in os.walk(os.path.join(ROOT, top)):
            files += [os.path.relpath(os.path.join(d, n), ROOT) for n in names
                      if n.endswith((".cpp", ".h", ".inc"))]
    files.sort()
    found = []
    for f in files:
        if f.startswith(ALLOWED):
            continue
        with open(os.path.join(ROOT, f), encoding="utf-8") as fh:
            in_comment = False
            for number, line in enumerate(fh, 1):
                code, in_comment = code_of(line, in_comment)
                if re.search(r"\bnullptr\b", TYPE_USE.sub("", code)):
                    found.append(f"{f}:{number}: {line.strip()}")
    return found


def code_of(line, in_comment):
    """The line without comments and string or character literals (the
    keyword's own spelling, "nullptr", is not a use), and whether a block
    comment is still open at its end."""
    code = []
    i = 0
    while i < len(line):
        if in_comment:
            end = line.find("*/", i)
            if end < 0:
                return "".join(code), True
            in_comment = False
            i = end + 2
        elif line.startswith("/*", i):
            in_comment = True
            i += 2
        elif line.startswith("//", i):
            break
        elif line[i] in "\"'":
            literal = re.match(r"(['\"])(\\.|(?!\1).)*\1", line[i:])
            if not literal:
                break
            code.append(" ")
            i += literal.end()
        else:
            code.append(line[i])
            i += 1
    return "".join(code), in_comment


def main():
    found = uses()
    for line in found:
        print(line)
    if not found:
        print("cxx-nullptr: 0")
        return 0
    print(f"cxx-nullptr: {len(found)} lines with nullptr: "
          "use Optional, CheckedSpan or \"\"")
    if "--check" in sys.argv:
        return 1
    return 0


sys.exit(main())
