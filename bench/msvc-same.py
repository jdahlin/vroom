#!/usr/bin/env python3
"""msvc-same.py: the MSVC-built vpp gives the Linux-built vpp's objects (doc/PLAN-msvc-host.md H6).

  bench/msvc-same.py ref [--vpp P] [-j N]      # Linux: compile src/test/vcc/*.c, save build/msvc-same-ref.json
  bench/msvc-same.py check --vpp vpp.exe       # either host: compile again, compare with the saved run

Every test is compiled with -c -O2 for x86_64-linux-gnu against a copy of the
headers (build/msvc-sysroot: usr/include and clang's resource headers), so the
two hosts read the same bytes.  A test is the object's SHA-256 (or "fail:" and
the exit status and stderr's hash when the compile fails); a difference is a
host dependence.  The Windows side runs this script under uv in the VM
(bench/msvc-cmake.ps1 same).
"""
import argparse, glob, hashlib, json, os, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
REF = os.path.join(ROOT, "build", "msvc-same-ref.json")


def flags(sysroot):
    return ["-c", "-O2", "--target=x86_64-linux-gnu", "-nostdinc",
            "-isystem", os.path.join(ROOT, "src", "headers"),
            "-isystem", os.path.join(sysroot, "res"),
            "-isystem", os.path.join(sysroot, "usr", "include", "x86_64-linux-gnu"),
            "-isystem", os.path.join(sysroot, "usr", "include")]


CXX_FLAGS = ["-x", "c++", "-std=c++20", "-fno-exceptions", "-fno-rtti", "-w"]


def one(vpp, sysroot, src, extra=()):
    with tempfile.TemporaryDirectory() as d:
        out = os.path.join(d, "o.o")
        r = subprocess.run([vpp, *flags(sysroot), *extra, os.path.basename(src), "-o", out], capture_output=True, cwd=os.path.dirname(src))
        if r.returncode == 0 and os.path.exists(out):
            return os.path.basename(src), hashlib.sha256(open(out, "rb").read()).hexdigest()[:16]
        if os.environ.get("MSVC_SAME_SHOW"):
            print(os.path.basename(src), r.stderr.decode(errors="replace")[:400].replace("\r", ""))
        return os.path.basename(src), f"fail:{r.returncode}"


def assemble(vasm, src):
    """vasm over one src/test/vas-obj file, as vtest suite vas-obj runs it."""
    name = os.path.basename(src)
    target = []
    if name.startswith("x86-"):
        target = ["--target=x86_64"]
    elif name.startswith("win64-"):
        target = ["--target=x86_64-w64-mingw32"]
    with tempfile.TemporaryDirectory() as d:
        out = os.path.join(d, "o.o")
        r = subprocess.run([vasm, *target, src, "-o", out], capture_output=True, cwd=os.path.dirname(src))
        if r.returncode == 0 and os.path.exists(out):
            return name, hashlib.sha256(open(out, "rb").read()).hexdigest()[:16]
        return name, "fail:%d:%s" % (r.returncode, hashlib.sha256(r.stderr.replace(b"\r", b"").replace(src.encode(), b"F")).hexdigest()[:8])


def link(vpp, vlink, sysroot, src):
    """vpp compiles src, vlink -r (relocatable) and a static link without libraries read it: the outputs' hashes."""
    with tempfile.TemporaryDirectory() as d:
        obj = os.path.join(d, "o.o")
        r = subprocess.run([vpp, *flags(sysroot), os.path.basename(src), "-o", obj], capture_output=True, cwd=os.path.dirname(src))
        if r.returncode != 0 or not os.path.exists(obj):
            return os.path.basename(src), f"fail:compile:{r.returncode}"
        out = []
        for name, args in (("r", ["-r"]), ("s", ["-shared"])):
            dest = os.path.join(d, name + ".out")
            k = subprocess.run([vlink, *args, obj, "-o", dest], capture_output=True, cwd=d)
            if k.returncode == 0 and os.path.exists(dest):
                out.append(hashlib.sha256(open(dest, "rb").read()).hexdigest()[:8])
            else:
                out.append("fail%d" % k.returncode)
        return os.path.basename(src), "+".join(out)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("mode", choices=["ref", "check"])
    ap.add_argument("--vpp", default=os.path.join(ROOT, "build", "linux", "src", "vpp"))
    ap.add_argument("-j", type=int, default=6)
    ap.add_argument("--sysroot", default=os.path.join(ROOT, "build", "msvc-sysroot"))
    ap.add_argument("--tool", choices=["vpp", "vasm", "vlink", "cxx"], default="vpp")
    ap.add_argument("--vlink", default=os.path.join(ROOT, "build", "linux", "src", "vlink"))
    ap.add_argument("pat", nargs="*")
    a = ap.parse_args()
    ref_file = REF
    srcs = sorted(glob.glob(os.path.join(ROOT, "src", "test", "vcc", "*.c")))
    run = lambda s: one(a.vpp, a.sysroot, s)
    if a.tool == "vlink":
        ref_file = REF.replace("same-ref", "same-vlink-ref")
        run = lambda s: link(a.vpp, a.vlink, a.sysroot, s)
    if a.tool == "cxx":
        ref_file = REF.replace("same-ref", "same-cxx-ref")
        srcs = sorted(glob.glob(os.path.join(ROOT, "src", "test", "cxx", "run", "*.cpp")))
        run = lambda s: one(a.vpp, a.sysroot, s, [*CXX_FLAGS, "-I", os.path.join(ROOT, "src", "test", "rt", "include")])
    if a.tool == "vasm":
        ref_file = REF.replace("same-ref", "same-vasm-ref")
        srcs = sorted(glob.glob(os.path.join(ROOT, "src", "test", "vas-obj", "*.s")))
        run = lambda s: assemble(a.vpp, s)
    if a.pat:
        srcs = [s for s in srcs if any(p in s for p in a.pat)]
    with ThreadPoolExecutor(a.j) as ex:
        got = dict(ex.map(run, srcs))
    if a.mode == "ref":
        json.dump(got, open(ref_file, "w"), indent=0, sort_keys=True)
        print(f"msvc-same: {len(got)} objects saved ({sum(v.startswith('fail') for v in got.values())} failures)")
        return
    ref = json.load(open(ref_file))
    bad = sorted(k for k, v in got.items() if ref.get(k) != v)
    for k in bad[:40]:
        print(f"DIFF {k}: ref {ref.get(k)} got {got[k]}")
    print(f"msvc-same: {len(got) - len(bad)}/{len(got)} identical")
    sys.exit(1 if bad else 0)


main()
