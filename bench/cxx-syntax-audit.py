#!/usr/bin/env python3
"""
bench/cxx-syntax-audit.py: what the type system does not tell about the syntax views.

A node (a view) and a token (token_index) are different types, and neither
converts to an integer or to the other without saying so: the compiler finds
a node used as a token.  One thing it cannot find, which clang-tidy's
query-based custom check reports
(src/frontend/cplusplus/syntax-audit.clang-tidy: a clang-query matcher on
the real types):

  * an element's index() as a condition: it is 0 for a token, where the
    question is whether there is a child (test the element: if (x));
  * in the mangler (abi/itanium/mangling/), a child read by its position
    (n[0], n[i]): it reads the tree through the views of syntax-views.inc,
    which name each part and check the node's shape (a view the mangler
    lacks is an ALTERNATIVES entry of src/tools/gen-syntax-views.py, a
    shortcut over views a helper in mangling-internal.h);
  * the same in the analysis (sema/), held per file against
    bench/cxx-syntax-audit.baseline while it moves onto the views: a file
    may read fewer children by position, never more (--bless rewrites it).

The trap of -DVCC_CHECK_SYNTAX_VIEWS (SyntaxElement::index() of a token, a
node converted to a view of another kind), run by cxx-run.py and
cxx-sema.py, is the net for the rest.  Skipped without clang-tidy.

And, with or without clang-tidy, every reinterpret_cast and const_cast of
the front end says why it is safe: a comment starting with the cast's name
("reinterpret_cast: ..."), on its line or the few above it
(doc/RESEARCH-cxx-style.md, rule 19; C-style casts are -Wold-style-cast's).

  bench/cxx-syntax-audit.py [-j N] [FILE...]     exit 1 if any use is found
  bench/cxx-syntax-audit.py --casts [FILE...]    the casts' comments only (<1 s)
  bench/cxx-syntax-audit.py --bless              rewrite sema/'s baseline
"""
import argparse
import concurrent.futures
import glob
import os
import re
import shutil
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FRONT = os.path.join(ROOT, "src", "frontend", "cplusplus")

CONFIG = os.path.join(FRONT, "syntax-audit.clang-tidy")
BASELINE = os.path.join(ROOT, "bench", "cxx-syntax-audit.baseline")
POSITIONAL = "a child read by its position"

FLAGS = ["-x", "c++", "-std=gnu++23", "-fno-exceptions", "-fno-rtti",
         "-D_GNU_SOURCE", "-I" + os.path.join(ROOT, "src", "include"),
         "-I" + os.path.join(ROOT, "src", "include", "host-posix"),
         '-DVCC_INCDIR="/x"', "-Wno-everything"]
# headers the build generates (frontend/integer-builtins.inc)
FLAGS += ["-I" + d for d in
          glob.glob(os.path.join(ROOT, "build", "src", "generated", "include")) +
          glob.glob(os.path.join(ROOT, "build", "*", "src", "generated",
                                 "include"))]


def find_tidy():
    for name in ("clang-tidy", "clang-tidy-23", "clang-tidy-22", "clang-tidy-21"):
        path = shutil.which(name)
        if path:
            return path
    return None


def files():
    # (walked, not git ls-files: CI's checkout is an archive without .git)
    found = sorted(os.path.relpath(os.path.join(d, n), FRONT)
                   for d, _, names in os.walk(FRONT)
                   for n in names if n.endswith(".cpp"))
    # lower/ and the parser's infrastructure (parser/*.cpp, not its clauses)
    return [os.path.join(FRONT, f) for f in found
            if not f.startswith("lower/")
            and not (f.startswith("parser/") and f.count("/") == 1)]


CAST = re.compile(r"\b(reinterpret_cast|const_cast)\s*<")
# comments and literals, so that a cast named in one is not a cast
SKIP = re.compile(r"""/\*.*?\*/|//[^\n]*|"(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\\n])*'""",
                  re.S)
REACH = 4  # lines above a cast where its comment may end


def blank(match):
    return re.sub(r"[^\n]", " ", match.group())


def unexplained_casts(path):
    with open(path) as f:
        text = f.read()
    lines = text.split("\n")
    found = []
    for number, code in enumerate(SKIP.sub(blank, text).split("\n")):
        for m in CAST.finditer(code):
            name = m.group(1)
            near = "\n".join(lines[max(0, number - REACH):number + 1])
            if not re.search(r"(/\*|//)\s*%s: \S" % name, near):
                found.append((path, number + 1, "%s without a comment "
                              '"%s: why it is safe"' % (name, name)))
    return found


def cast_files():
    # (walked, not git ls-files: CI's container cannot run git on the checkout)
    found = []
    for top in ("src/frontend/cplusplus", "src/include/frontend/cplusplus"):
        for d, _, names in os.walk(os.path.join(ROOT, top)):
            found += [os.path.join(d, n) for n in names
                      if n.endswith((".cpp", ".h", ".inc"))]
    return sorted(found)


def report(found):
    for path, line, message in found:
        print("%s:%d: %s" % (os.path.relpath(path, ROOT), line, message))
    return len(found)


def audit(tidy, path):
    run = subprocess.run([tidy, "--experimental-custom-checks", "--quiet",
                          "--config-file=" + CONFIG, path, "--"] + FLAGS,
                         capture_output=True, text=True)
    found = []
    for line in run.stdout.splitlines() + run.stderr.splitlines():
        m = re.match(r"(.+?):(\d+):(\d+): (warning|error): (.*)", line)
        if m:
            found.append((m.group(1), int(m.group(2)), m.group(5)))
    return found


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("-j", type=int, default=os.cpu_count())
    ap.add_argument("--casts", action="store_true",
                    help="only the comments of reinterpret_cast and const_cast")
    ap.add_argument("--bless", action="store_true",
                    help="rewrite the baseline of sema/'s positional reads")
    ap.add_argument("files", nargs="*")
    args = ap.parse_args()
    named = [os.path.abspath(f) for f in args.files]
    casts = named or cast_files()
    unexplained = report([x for p in casts for x in unexplained_casts(p)])
    print("cxx-syntax-audit: casts: %d files, %d finding(s)"
          % (len(casts), unexplained))
    if args.casts:
        return int(unexplained > 0)
    tidy = find_tidy()
    if not tidy:
        print("cxx-syntax-audit: views skipped (no clang-tidy)")
        return int(unexplained > 0)
    paths = named or files()
    bad = 0
    held = {}  # sema/ file -> its positional reads, against the baseline
    with concurrent.futures.ThreadPoolExecutor(args.j) as pool:
        for found in pool.map(lambda p: audit(tidy, p), paths):
            free = []
            for f in found:
                rel = os.path.relpath(os.path.abspath(f[0]), FRONT)
                if rel.startswith("sema/") and POSITIONAL in f[2]:
                    held.setdefault(rel, set()).add(f[1])
                else:
                    free.append(f)
            bad += report(free)
    counts = {f: len(lines) for f, lines in held.items()}
    if args.bless:
        with open(BASELINE, "w") as out:
            out.write("# sema/ files and their lines that read a syntax "
                      "child by position\n# (bench/cxx-syntax-audit.py "
                      "--bless); a file may go down, never up\n")
            for f in sorted(counts):
                out.write("%d %s\n" % (counts[f], f))
        print("cxx-syntax-audit: baseline: %d files, %d lines"
              % (len(counts), sum(counts.values())))
    else:
        base = {}
        with open(BASELINE) as f:
            for line in f:
                if line.strip() and not line.startswith("#"):
                    n, name = line.split()
                    base[name] = int(n)
        checked = {os.path.relpath(p, FRONT) for p in paths}
        for f in sorted(checked):
            now, was = counts.get(f, 0), base.get(f, 0)
            if now > was:
                print("src/frontend/cplusplus/%s: %d line(s) read a child by "
                      "position, baseline %d: read it through the node's "
                      "view (syntax-views.inc)" % (f, now, was))
                bad += 1
            elif now < was:
                print("src/frontend/cplusplus/%s: %d positional line(s), "
                      "baseline %d: --bless" % (f, now, was))
        print("cxx-syntax-audit: sema/ positional reads: %d lines "
              "(baseline %d)" % (sum(counts.values()),
                                 sum(base.get(f, 0) for f in checked)))
    print("cxx-syntax-audit: %d files, %d finding(s)" % (len(paths), bad))
    return int(bad + unexplained > 0)


if __name__ == "__main__":
    sys.exit(main())
