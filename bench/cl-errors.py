#!/usr/bin/env python3
"""Every cl error of the given files (host-syntax.py's flags), in the Windows VM:
uv run --python 3.13 bench\\cl-errors.py src/frontend/c/builtins-fold.cpp ..."""
import importlib.util, os, subprocess, sys

here = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location("hs", os.path.join(here, "host-syntax.py"))
hs = importlib.util.module_from_spec(spec)
spec.loader.exec_module(hs)
env = hs.msvc_env()
for f in sys.argv[1:]:
    r = subprocess.run([env["CL_EXE"], *hs.MSVC_FLAGS, f], cwd=hs.ROOT, env=env,
                       capture_output=True, text=True, errors="replace")
    print("==", f)
    print("\n".join(l[:230] for l in r.stdout.splitlines() if "error" in l)[:4000])
