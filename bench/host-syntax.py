#!/usr/bin/env python3
"""host-syntax.py: how far vcc's sources are from compiling with another host compiler.

Runs the compiler's syntax-only mode on each .cpp of src/ (test/ excluded),
file by file as `--no-unity` builds, in parallel, and groups the first error
of each file (doc/PLAN-msvc-host.md):

    uv run bench/host-syntax.py [--compiler msvc|gcc] [-j N] [--dir src/common] [--top 25] [-v] [PAT...]

msvc (default on Windows) is `cl /Zs`, run in the Windows VM; gcc (default
elsewhere) is `g++ -fsyntax-only`, which needs `cmake --build --preset vcc` once
for the generated headers.  A compiler stops at a fatal error (a missing
header), so a file's first error is what is reported; fixing the biggest
group moves the most files.  The result of each run is written to
build/host-syntax-COMPILER.json.
"""
import argparse, collections, json, os, re, shutil, subprocess, sys
from concurrent.futures import ThreadPoolExecutor

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VCVARS = r"C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
GCC_FLAGS = ["-std=gnu++23", "-fno-exceptions", "-D_GNU_SOURCE", "-fsyntax-only", "-w", "-Isrc/include",
             "-Isrc/include/host-posix", "-Ibuild/linux/src/generated/include", "-Isrc"]
GCC_ERR = re.compile(r"^(?P<file>[^:\s]+):(?P<line>\d+):(?:\d+:)? (?:fatal )?error: (?P<msg>.*)$")
MSVC_FLAGS = ["/nologo", "/std:c++latest", "/permissive-", "/Zc:__cplusplus", "/Zc:preprocessor",
         "/utf-8", "/EHs-c-", "/GR-", "/w", "/Zs", "/D_CRT_SECURE_NO_WARNINGS", "/DNOMINMAX",
         "/D_CRT_NONSTDC_NO_DEPRECATE", "/DWIN32_LEAN_AND_MEAN", "/FIhost/posix.h", "/I", "src/include/host-windows", "/I", "src/include", "/I", "build/linux/src/generated/include", "/I", "src"]
ERR = re.compile(r"^(?P<file>.*?)\((?P<line>\d+)(?:,\d+)?\): (?:fatal )?error (?P<code>C\d+): (?P<msg>.*)$")


def msvc_env():
    """The environment vcvars64.bat sets."""
    out = subprocess.run(f'cmd /c ""{VCVARS}" >nul && set"', capture_output=True, text=True, check=True).stdout
    env = {k.upper(): v for k, v in (line.split("=", 1) for line in out.splitlines() if "=" in line)}
    env = {**{k.upper(): v for k, v in os.environ.items()}, **env}
    env["CL_EXE"] = shutil.which("cl", path=env["PATH"])  # CreateProcess searches our PATH, not env's
    return env


def sources(args):
    found = []
    for base, dirs, files in os.walk(os.path.join(ROOT, args.dir)):
        dirs[:] = [d for d in dirs if d != "test" and not d.startswith(".")]
        found += [os.path.join(base, f) for f in files if f.endswith(".cpp")]
    found = sorted(os.path.relpath(f, ROOT).replace("\\", "/") for f in found)
    if args.pat:
        found = [f for f in found if any(p in f for p in args.pat)]
    return found


def check(args, env, f):
    if args.compiler == "gcc":
        r = subprocess.run(["g++", *GCC_FLAGS, f], cwd=ROOT, capture_output=True, text=True, errors="replace")
        out, pat, marker = r.stderr, GCC_ERR, " error:"
    else:
        r = subprocess.run([env["CL_EXE"], *MSVC_FLAGS, f], cwd=ROOT, env=env, capture_output=True, text=True, errors="replace")
        out, pat, marker = r.stdout, ERR, " error C"
    errs = [m for m in map(pat.match, out.splitlines()) if m]
    count = sum(1 for line in out.splitlines() if marker in line)
    if r.returncode == 0:
        return {"file": f, "ok": True}
    first = {"code": "", **errs[0].groupdict()} if errs else {"file": f, "line": "0", "code": "?", "msg": out.strip()[:200]}
    first["diagnostic_file"] = first.pop("file")  # the header the error is in; "file" stays the translation unit
    return {"file": f, "ok": False, "errors": count, **first}


def normalize(msg):
    """Group messages that differ only in names: 'x' -> 'N', numbers dropped."""
    return re.sub(r"\d+", "#", re.sub(r"'[^']*'", "'N'", msg))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("-j", type=int, default=os.cpu_count())
    ap.add_argument("--compiler", choices=("msvc", "gcc"), default="msvc" if os.name == "nt" else "gcc")
    ap.add_argument("--dir", default="src")
    ap.add_argument("--top", type=int, default=25)
    ap.add_argument("-v", action="store_true", help="list every failing file")
    ap.add_argument("pat", nargs="*")
    args = ap.parse_args()
    env = msvc_env() if args.compiler == "msvc" else None
    files = sources(args)
    with ThreadPoolExecutor(args.j) as pool:
        results = list(pool.map(lambda f: check(args, env, f), files))
    bad = [r for r in results if not r["ok"]]
    print(f"{len(results) - len(bad)}/{len(results)} files compile")
    groups = collections.defaultdict(list)
    for r in bad:
        groups[(r["code"], normalize(r["msg"]))].append(r)
    for (code, msg), rs in sorted(groups.items(), key=lambda kv: -len(kv[1]))[: args.top]:
        print(f"{len(rs):5}  {code}  {msg[:110]}".replace("  ", " ", 1) if not code else f"{len(rs):5}  {code}  {msg[:110]}")
        print(f"         e.g. {rs[0]['diagnostic_file']}({rs[0]['line']})  {rs[0]['msg'][:90]}")
        if args.v:
            for r in rs:
                print(f"           {r['diagnostic_file']}({r['line']})")
    os.makedirs(os.path.join(ROOT, "build"), exist_ok=True)
    with open(os.path.join(ROOT, "build", f"host-syntax-{args.compiler}.json"), "w") as out:
        json.dump(results, out, indent=1)


if __name__ == "__main__":
    sys.exit(main())
