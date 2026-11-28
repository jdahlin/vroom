#!/usr/bin/env python3
"""Write compile_commands.json for vcc's own build: each compile command
that `make vcc` runs (the unity TUs included, which hold the files that are
not compiled alone), as make would run it from src/.  Taken from a dry run
(make -n -B), so it is the Makefile's own lines and needs no build first,
but the generated sources must exist (build once).

    python3 src/tools/compile-commands.py OUT.json [MAKE ARGS...]

vref (doc/vref.md) reads it to know every translation unit and its flags."""

import json
import os
from pathlib import Path
import shlex
import subprocess
import sys

SRC = Path(__file__).resolve().parent.parent


def commands(make_args):
    dry = subprocess.run(
        ["make", "-C", str(SRC), "-n", "-B", "--no-print-directory", *make_args],
        capture_output=True,
        text=True,
        check=True,
    ).stdout
    for line in dry.splitlines():
        try:
            words = shlex.split(line)
        except ValueError:
            continue
        if "-c" not in words or "-o" not in words:
            continue
        source = words[words.index("-c") + 1]
        if not source.endswith((".cpp", ".c", ".cc")):
            continue
        # (ccache in front of the compiler is not the compiler)
        if words and os.path.basename(words[0]) == "ccache":
            words = words[1:]
        yield {
            "directory": str(SRC),
            "file": str((SRC / source).resolve()),
            "arguments": words,
        }


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    out = Path(sys.argv[1])
    entries = list(commands(sys.argv[2:] or ["vcc"]))
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(entries, indent=1) + "\n")
    print(f"{out}: {len(entries)} compile commands")


main()
