---
name: msvc
description: Run Microsoft's C/C++ compiler (MSVC cl.exe, 19.52 / VS 14.52) locally under Wine as a third reference compiler beside clang and GCC. Use when a C++ conformance question needs another compiler's verdict, when clang and GCC disagree or both look wrong, or to check what MSVC does with a construct (_MSC_VER, /permissive-, MSVC-only extensions).
---

# MSVC as a reference compiler

MSVC is installed through msvc-wine at `~/dev/msvc` (MSVC 14.52.37025,
cl.exe 19.52.37029, `_MSC_VER` 1952).  The wrappers in
`~/dev/msvc/bin/x64/` (`cl`, `link`, `lib`, `dumpbin`, ...) run the
Windows tools under Wine with the include and library paths set; no
environment setup is needed.  Sources: `~/dev/msvc-wine-src`.

## Commands

```bash
CL=~/dev/msvc/bin/x64/cl
$CL /nologo /std:c++20 /permissive- /Zs t.cpp     # syntax and semantics only (as -fsyntax-only), ~0.7 s
$CL /nologo /std:c++latest /permissive- /Zs t.cpp # C++23 and later
$CL /nologo /std:c++20 /EHsc t.cpp && wine t.exe  # compile, link and run (x64)
$CL /nologo /std:c11 /TC /Zs t.c                  # C
```

- Always pass `/permissive-` for a conformance question: without it MSVC
  accepts much non-standard code.  `/Zc:...` options turn single
  conformance behaviours on or off.
- Diagnostics look like `t.cpp(14): error C2872: ...`, on stdout.  Grep for
  `error C`, `warning C` or `fatal error`.  The exit status is non-zero on
  an error.
- Wine paths: files are seen as `Z:\path`.  Run from a directory you can
  write to (the scratchpad); `/Zs` writes nothing.
- The first run after a reboot starts wineserver (a few seconds); later runs
  take under a second.

## Using it in vcc's work

- Clang is vcc's reference (AGENTS.md), but the standard decides.  When
  clang's verdict looks wrong, compare clang, GCC (`g++-15`) and MSVC, and
  quote the standard's paragraph (`docs/cxx-spec/`).  Write the comparison
  as a table: case, the standard, vcc, clang, GCC, MSVC.
- A crash (`fatal error C1001: Internal compiler error`) or another bug
  worth reporting goes in `doc/UPSTREAM-BUGS.md` under its own MSVC
  heading: smallest input, the exact version (`cl /Bv` prints it), the
  command, and what the standard says.
- MSVC is not in any harness or in CI; use it by hand for single cases.
