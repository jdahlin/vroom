#!/usr/bin/env python3
"""Vendor the TableGen files a backend reads into contrib/llvm-td/.

  bench/vendor-llvm-td.py [--from DIR] [--to DIR] TARGET...

DIR is work/testsuites/llvm-td (bench/fetch-testsuites.sh llvm-td).  The files
are copied unmodified at their upstream paths: the transitive includes of
lib/Target/TARGET/TARGET.td, and LLVM's licence; REVISION holds the commit and
SHA256SUMS each file's digest.  The IR intrinsics of other targets are not
copied: the evaluator skips an include that is not there
(Database::skip_missing_includes), so a build reads only what it needs."""
import argparse, hashlib, os, re, shutil, subprocess, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
INC = re.compile(r'^\s*include\s+"([^"]+)"', re.M)
# IR intrinsics are per target: only these are wanted
INTRINSICS = {"X86": "llvm/IR/IntrinsicsX86.td", "AArch64": "llvm/IR/IntrinsicsAArch64.td"}


def closure(src, target):
    llvm = os.path.join(src, "llvm")
    dirs = [os.path.join(llvm, "include"), os.path.join(llvm, "lib/Target", target)]
    start = os.path.join(llvm, "lib/Target", target, target + ".td")
    seen, todo = set(), [start]
    wanted_intrinsics = {INTRINSICS[t] for t in TARGETS}
    while todo:
        path = todo.pop()
        if path in seen:
            continue
        seen.add(path)
        text = open(path, encoding="utf-8").read()
        for name in INC.findall(text):
            if re.match(r"llvm/IR/Intrinsics\w+\.td", name) and name not in wanted_intrinsics \
                    and name != "llvm/IR/Intrinsics.td":
                continue
            for d in [os.path.dirname(path)] + dirs:
                cand = os.path.join(d, name)
                if os.path.exists(cand):
                    todo.append(cand)
                    break
            else:
                sys.exit(f"{path}: include {name} not found")
    return seen


def main():
    global TARGETS
    ap = argparse.ArgumentParser()
    ap.add_argument("targets", nargs="+")
    ap.add_argument("--from", dest="src", default=os.path.join(ROOT, "work/testsuites/llvm-td"))
    ap.add_argument("--to", default=os.path.join(ROOT, "contrib/llvm-td"))
    a = ap.parse_args()
    TARGETS = a.targets
    files = set()
    for t in a.targets:
        files |= closure(a.src, t)
    files.add(os.path.join(a.src, "llvm/LICENSE.TXT"))
    shutil.rmtree(a.to, ignore_errors=True)
    sums = []
    for f in sorted(files):
        rel = os.path.relpath(f, a.src)
        dst = os.path.join(a.to, rel)
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        shutil.copyfile(f, dst)
        sums.append(f"{hashlib.sha256(open(f, 'rb').read()).hexdigest()}  {rel}")
    rev = subprocess.run(["git", "-C", a.src, "rev-parse", "HEAD"], capture_output=True, text=True).stdout.strip()
    open(os.path.join(a.to, "REVISION"), "w").write(rev + "\n")
    open(os.path.join(a.to, "SHA256SUMS"), "w").write("\n".join(sums) + "\n")
    open(os.path.join(a.to, "README.md"), "w").write(
        "# LLVM TableGen inputs\n\nUnmodified upstream files (see `REVISION`, `SHA256SUMS`, "
        "`llvm/LICENSE.TXT`), made by `bench/vendor-llvm-td.py " + " ".join(a.targets) +
        "`.  Read by `src/tools/tablegen` for the instruction bindings "
        "(doc/PLAN-instruction-bindings.md).\n")
    total = sum(os.path.getsize(f) for f in files)
    print(f"{len(files)} files, {total/1e6:.1f} MB -> {a.to}")


main()
