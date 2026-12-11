#!/usr/bin/env python3
"""msvc-build.py: vpp built by MSVC (doc/PLAN-msvc-host.md H5), in the Windows VM:

  uv run --python 3.13 bench\\msvc-build.py [-j N] [-O LEVEL] [--link-only] [PAT...]

Compiles the sources of bench/msvc-vpp-sources.txt (the objects of the vpp
target, from a --no-unity Linux build: ninja -t inputs vpp) one by one with cl
and links build\\msvc\\vpp.exe.  A source that fails is listed with its first
error; the link is attempted when every source compiled.  Objects are kept, so a
rerun compiles only what has no object or is older than its source.
"""
import argparse, importlib.util, os, subprocess, sys
from concurrent.futures import ThreadPoolExecutor

here = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location("hs", os.path.join(here, "host-syntax.py"))
hs = importlib.util.module_from_spec(spec)
spec.loader.exec_module(hs)
ROOT = hs.ROOT
OBJ = os.path.join(ROOT, "build", "msvc", "obj")


def flags(opt):
    f = [x for x in hs.MSVC_FLAGS if x not in ("/Zs", "/w")]
    f += ["/W1", "/c", opt, "/DVLEX_SCALAR=1", "/DVCC_INCDIR=\"src/headers\""]
    return f


def compile_one(env, opt, src):
    rel = src
    obj = os.path.join(OBJ, rel.replace("/", "_").replace(".cpp", ".obj"))
    path = os.path.join(ROOT, "src", rel)
    if os.path.exists(obj) and os.path.getmtime(obj) >= os.path.getmtime(path):
        return src, obj, None
    r = subprocess.run([env["CL_EXE"], *flags(opt), "/Fo" + obj, "/Fdbuild\\msvc\\vc.pdb", path], cwd=ROOT, env=env,
                       capture_output=True, text=True, errors="replace")
    if r.returncode == 0:
        return src, obj, None
    errs = [l for l in r.stdout.splitlines() if " error " in l]
    return src, None, (errs[0] if errs else r.stdout[-300:])


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("-j", type=int, default=16)
    ap.add_argument("-O", default="/O1")
    ap.add_argument("--link-only", action="store_true")
    ap.add_argument("pat", nargs="*")
    a = ap.parse_args()
    env = hs.msvc_env()
    os.makedirs(OBJ, exist_ok=True)
    srcs = [s for s in open(os.path.join(here, "msvc-vpp-sources.txt")).read().split() if s.endswith(".cpp")]
    todo = [s for s in srcs if not a.pat or any(p in s for p in a.pat)]
    objs, bad = [], []
    with ThreadPoolExecutor(a.j) as ex:
        for src, obj, err in ex.map(lambda s: compile_one(env, a.O, s), todo):
            if obj:
                objs.append(obj)
            else:
                bad.append((src, err))
    for src, err in sorted(bad):
        print(f"FAIL {src}: {err[:200] if err else ''}")
    print(f"{len(objs)}/{len(todo)} compiled")
    if bad or a.pat:
        sys.exit(1)
    out = os.path.join(ROOT, "build", "msvc", "vpp.exe")
    rsp = os.path.join(ROOT, "build", "msvc", "link.rsp")
    with open(rsp, "w") as f:
        f.write("\n".join(['"%s"' % o for o in objs]))
    r = subprocess.run([env["CL_EXE"].replace("cl.exe", "link.exe"), "/nologo", "/OUT:" + out, "/STACK:8388608",
                        "/FORCE:MULTIPLE" if False else "/INCREMENTAL:NO", "@" + rsp,
                        "kernel32.lib", "user32.lib", "psapi.lib", "ws2_32.lib"],
                       cwd=ROOT, env=env, capture_output=True, text=True, errors="replace")
    print("\n".join(r.stdout.splitlines()[:60]))
    sys.exit(r.returncode)


main()
