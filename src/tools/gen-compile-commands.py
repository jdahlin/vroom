#!/usr/bin/env python3
"""Write compile_commands.json for the clang tools (clang-tidy, clangd, ...).

One entry per source file, with the flags the file-by-file build
(`make VCC_UNITY=`) compiles it with: the commands come from `make -n -B`,
so per-target flags (CPLUSPLUS_FLAGS, -DVLD_MAIN, -DVSH) are those of the
Makefile.  Every file compiles alone (AGENTS.md), so the database covers
what the unity build compiles in one TU.

    src/tools/gen-compile-commands.py [-o FILE] [make variables...]

Default output: compile_commands.json at the top of the checkout, where
clang tools look for it.  Run by `make -C src compile-commands`.
"""
import argparse
import json
import os
import shlex
import subprocess
import sys

SRC = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TOP = os.path.dirname(SRC)


def commands(make_vars):
    # the default OUT, whose generated/include the commands name: make vcc first
    out = subprocess.run(
        ["make", "-n", "-B", "VCC_UNITY=", "CCACHE=", *make_vars, "vcc"],
        cwd=SRC, capture_output=True, text=True, check=True).stdout
    seen = {}
    for line in out.splitlines():
        try:
            argv = shlex.split(line)
        except ValueError:
            continue
        if "-c" not in argv:
            continue
        i = argv.index("-c")
        if i + 1 >= len(argv):
            continue
        src = argv[i + 1]
        if not src.endswith((".cpp", ".S")) or src in seen:
            continue
        # dependency files are of no use to the tools and name a directory that does not exist
        keep, skip = [], 0
        for a in argv:
            if skip:
                skip -= 1
            elif a in ("-MF",):
                skip = 1
            elif a not in ("-MMD", "-MP"):
                keep.append(a)
        seen[src] = {"directory": SRC, "file": os.path.join(SRC, src), "arguments": keep}
    return list(seen.values())


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("-o", default=os.path.join(TOP, "compile_commands.json"))
    ap.add_argument("make_vars", nargs="*", help="VAR=VALUE passed to make")
    args = ap.parse_args()
    db = commands(args.make_vars)
    if not db:
        sys.exit("gen-compile-commands: make -n printed no compile command")
    tmp = args.o + ".tmp"
    with open(tmp, "w") as f:
        json.dump(db, f, indent=1)
        f.write("\n")
    os.replace(tmp, args.o)
    print(f"{args.o}: {len(db)} files")


if __name__ == "__main__":
    main()
