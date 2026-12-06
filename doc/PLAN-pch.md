# PLAN-pch: precompiled headers with clang's command line

Goal: LLVM's CMake-PCH build (`work/llvm-build/clang/compile_commands.json`)
compiles with less CPU and memory than today, with clang's command-line
behaviour.  Decided: no clang `.pch` format (neither read nor written); a vcc
PCH is a *recipe plus an optional image* under the same names.  A clang-made
`.pch` gets clang's "input is not a PCH file" error.  Leniency as clang's
(extra -D, changed -I/-W, -g, -fvisibility accepted).  The image (P3) is a
fixed-address memory image tied to the vcc build, ignored when unusable.

The design, steps and gates are the task statement's: P0 experiments E1-E10,
P1 recipe PCH, P2 worker keyed by the recipe, P4 `-g` across the boundary,
P3 the image, P5 per-TU work that scales with the prefix, P6 chained PCH and
the small flags, P7 a C image.  Order: P0, P1, P2 and P4, P3, P5, P6, P7.

## Status

| step | status |
|---|---|
| P0 experiments | not done |
| P1 recipe PCH | **done** (2026-12-06) except the per-flag audit of deltas (needs the boundary work of P2) and a libFuzzer target (a truncation sweep is in `bench/vcc-pch.py`) |
| P2 worker by recipe | not started |
| P4 `-g` across boundary | not started |
| P3 image | not started |
| P5 | not started |
| P6 | not started |
| P7 | not started |

## P1: what exists

`src/driver/pch.cpp`; options in `cmdline.cpp`; the calls in `job.cpp`.

- **Build**: `-x c-header|c++-header` or `-emit-pch`: the header is analysed
  (`-fsyntax-only`, errors fail the build), and the recipe is written to `-o`
  (default `F.gch`).  `-MD/-MF` gives the inputs, as clang's.  File format:
  text, magic `VCCPCH 1`, the options that must match (language and standard,
  -O level, -fPIC/-fPIE, fast-math), the header's real path, the command
  line's `#define`/`#undef` text, one `input SIZE MTIME PATH` per file the build
  read.
- **Use**: `-include-pch F` (last wins) validates after the whole command
  line is parsed, then puts `#include "HEADER"` before every `-include` (the
  textual meaning: a recipe re-run).  Errors with clang's text: missing
  file (2 errors), not a PCH, language differs (`C++20 was disabled in
  precompiled file ... but is currently enabled`), `OptimizationLevel differs`,
  `is pie differs`, fast-math, `definition of macro 'M' differs between the
  precompiled file ... ('1') and the command line ('2')`, and the stale input
  (`file ... has been modified since the precompiled header ... was built`
  with the size or mtime note).  Accepted and ignored: `-ignore-pch`,
  `-fno-validate-pch`, `-fpch-codegen`, `-fpch-debuginfo`,
  `-fpch-instantiate-templates`, `-fno-pch-timestamp`,
  `-fpch-validate-input-files-content`, `-building-pch-with-obj`.
  `-fno-validate-pch` skips the mtime check; sizes are always checked.
  `-fno-validate-pch` skips the mtime check; sizes are still compared.
- Implicit PCH: the first `-include F` with `F.pch`/`F.gch` beside it uses it
  (an unusable file is skipped silently, as clang); a later `-include F` with
  such a file warns `precompiled header '...' was ignored because '-include F' is
  not first '-include'`.  Chained: `-include-pch P` while building writes a
  `parent` block, so the new file includes P's header first.
  `-fpch-validate-input-files-content` stores an XXH3 per input, so a touched
  file with the same bytes passes.  The recipe ends with `end`: a truncated file
  is "not a PCH".
- The old rule (`-include-pch F.pch` beside `-include F`, the pch ignored) is
  gone: the file is now the vcc recipe, and `-include F` is processed after it
  as in clang.

### Tests and numbers

- `bench/vcc-pch.py` (cases in `src/test/pch`, <2 s; `--clang` runs the same
  cases through clang, same verdicts and message text).
- `bench/llvm/run.py --pch`: CMake's commands unmodified (the `-emit-pch`
  commands run first into `build/llvm/pch/`): sample of 201 LLVM TUs (every
  25th, 5 -emit-pch included): 200 compile; the one failure is a front-end
  gap in gtest-matchers.h, independent of PCH.
- `vcc-ctests --suite vcc` 497/497, `cxx-depfile` ok, `vcc-driver` unchanged
  (228/365 here with and without the change: libvccrt.a missing).
- LLVMSupport's PCH on APInt.cpp (-O3 -c): recipe use produces an object
  byte-identical to textual `-include`; 0.40 s wall each, i.e. no speedup
  (P1's expectation: the recipe re-runs the prefix per TU).  Building the PCH
  takes 0.33 s.

## Next

P2 needs the prefix worker (`src/server/cxx-prefix-worker.cpp`) keyed by the
recipe hash with the TU's option deltas applied at the boundary; P3 depends on
the P0 experiments E1-E3 first.  Memory numbers (peak RSS) are not measured
yet; nothing so far changes them.
