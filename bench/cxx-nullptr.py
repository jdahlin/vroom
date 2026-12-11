#!/usr/bin/env python3
"""No nullptr in the C++ front end.

Absence is Optional<T> or Optional<T &> (optional.h), an empty run is
CheckedSpan (owned.h), an absent string is "".  nullptr stays only in the
containers themselves and where it names the null pointer type
(std_nullptr_t, decltype(nullptr)).  Generated .inc files count too.

  bench/cxx-nullptr.py            list every nullptr
  bench/cxx-nullptr.py --check    the same, exit 1 if there is one
  bench/cxx-nullptr.py --selftest the scanner's cases (raw strings over lines,
                                  digit separators, unterminated literals)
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
            state = False
            for number, line in enumerate(fh, 1):
                code, state = code_of(line, state)
                if re.search(r"\bnullptr\b", TYPE_USE.sub("", code)):
                    found.append(f"{f}:{number}: {line.strip()}")
    return found


def literal_end(line, i):
    """The index after the string or character literal opening at line[i],
    or -1 when the line ends inside it (a scan without regular expressions:
    an unterminated literal costs one pass)."""
    quote = line[i]
    i += 1
    while i < len(line):
        if line[i] == "\\":
            i += 2
        elif line[i] == quote:
            return i + 1
        else:
            i += 1
    return -1


def digit_separator(line, i):
    """Whether the ' at line[i] is inside a number (1'000, 0x1'F), not the
    start of a character literal."""
    j = i
    while j > 0 and (line[j - 1].isalnum() or line[j - 1] in "_'."):
        j -= 1
    return j < i and line[j].isdigit()


def raw_open(line, i):
    """The raw string opening at line[i] (R", u8R", LR", ...): its closing
    sequence `)delim"` and the index after the opening `(`, or None."""
    j = i
    while j > 0 and (line[j - 1].isalnum() or line[j - 1] == "_"):
        j -= 1
    if line[j:i] not in ("R", "u8R", "uR", "UR", "LR"):
        return None
    paren = line.find("(", i + 1)
    if paren < 0 or len(line[i + 1:paren]) > 16:
        return None
    return ")" + line[i + 1:paren] + '"', paren + 1


def code_of(line, state):
    """The line without comments and string or character literals (the
    keyword's own spelling, "nullptr", is not a use), and the state at its
    end: whether a block comment is open (True) or the closing sequence of
    a raw string that is (a str), else False."""
    code = []
    i = 0
    while i < len(line):
        if isinstance(state, str):
            end = line.find(state, i)
            if end < 0:
                return "".join(code), state
            i = end + len(state)
            state = False
            code.append(" ")
        elif state:
            end = line.find("*/", i)
            if end < 0:
                return "".join(code), True
            state = False
            i = end + 2
        elif line.startswith("/*", i):
            state = True
            i += 2
        elif line.startswith("//", i):
            break
        elif line[i] == "'" and digit_separator(line, i):
            i += 1
        elif line[i] == '"':
            raw = raw_open(line, i)
            if raw:
                state = raw[0]
                i = raw[1]
                continue
            end = literal_end(line, i)
            if end < 0:
                break
            code.append(" ")
            i = end
        elif line[i] == "'":
            end = literal_end(line, i)
            if end < 0:
                break
            code.append(" ")
            i = end
        else:
            code.append(line[i])
            i += 1
    return "".join(code), state


def selftest():
    def scan(*lines):
        state, out = False, []
        for line in lines:
            code, state = code_of(line, state)
            out.append(bool(re.search(r"\bnullptr\b", code)))
        return out

    cases = [
        (('const char *s = R"(', "/*", ')"; auto p = nullptr;'),
         [False, False, True]),
        (("auto n = 1'000; auto p = nullptr;",), [True]),
        (("char c = 'a'; // nullptr", 'auto s = "nullptr";'), [False, False]),
        (('auto s = R"x(a)" )x" + nullptr;',), [True]),
        (('"' + "\\" * 200,), [False]),  # unterminated: one pass
    ]
    bad = [c for c, want in cases if scan(*c) != want]
    for c in bad:
        print(f"cxx-nullptr selftest: wrong result for {c!r}")
    return 1 if bad else 0


def main():
    if "--selftest" in sys.argv:
        return selftest()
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
