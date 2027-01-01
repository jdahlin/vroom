# Testing vroom

Every test is a line in [src/tests.cmake](../src/tests.cmake)
(fast, checkout-only ones also in [src/ci-tests.cmake](../src/ci-tests.cmake)).
Almost all of them are suites of **vtest**, one C++ program
([src/bin/vtest/](../src/bin/vtest/)) that collects test cases, compiles them
with vcc's driver and vlink in one process, runs the images and judges them
against checked-in expectations.  No test runs clang: clang's answers are
recorded once and checked in ([PLAN-no-clang-in-tests.md](PLAN-no-clang-in-tests.md)).

A change to documentation alone needs none of this, only the website's build ([AGENTS.md](../AGENTS.md), "Which checks a change needs").

## Quick start

```sh
cd src && cmake --preset vcc && cmake --build --preset vcc   # builds vtest with the rest
../build/linux/src/vtest --tests -L fast -j 8               # the fast set
```

```sh
build/linux/src/vtest                     # every suite this host can run
build/linux/src/vtest vcc -j 6            # one suite
build/linux/src/vtest cxx-run -O 0 -k virtual   # cxx-run cases whose id contains "virtual"
build/linux/src/vtest src/test/cxx/run/lambda.cpp   # every suite that covers this file, only its cases
build/linux/src/vtest cxx-run::lambda     # one case: SUITE::NAME (ids print as cxx-run/lambda)
build/linux/src/vtest --failed            # what failed last time
build/linux/src/vtest --help              # every option and every suite
```

## `vtest --tests` or `vtest SUITE`?

There is no CTest: configuring writes the tests of `src/tests.cmake` to
`build/linux/src/vtest-tests.list`, and `vtest --tests` runs them.

| Use | When |
| --- | --- |
| `vtest --tests` | everything registered.  Labels (`-L`): `fast`, `vtest`, `vir`, `x86`, `arm64`, `generic` (no `work/` corpora).  `--preset vir`, `x86`, `arm64`, `generic`, `checks`, `passes`, `asan`, `tsan`, `musl`, `macos`, `msvc`, `nightly` (every program at `-O0` to `-O3`, also `--pie` and `--pic`), `nightly-wasm` or `packages` runs one group.  `-N` lists, `-R PAT` selects, `-V` shows every output; a failure's log is `build/linux/src/vtest-tests-out/NAME.log` |
| `cmake --workflow --preset x86` (or `arm64`, ...), in `src/` | exactly what one CI job runs |
| `vtest SUITE ...` | iterating on one suite, case selection, `--bless` |

**The tests of a run share its cores** (`-j N`, by default all of them), for every preset.
The costliest test starts first (`COST`), and the next one as soon as a core is free.  A suite
takes a core for each of its cases and gives it back after it (`--cores`,
`src/bin/vtest/cores.h`), so it is as wide as the cores that are free, and one long case at its
end does not hold up the others.  A test that is as wide as the machine in another way (a
build) says `PROCESSORS`; it starts when that many cores are free at once.  So two tests run
at the same time unless they share a `RESOURCE_LOCK`: a test writes only to directories of its
own.  A suite's longest case is the least the run can take: split one of many seconds.

**A test leaves nothing behind.**  `vtest --tests` gives each test a temporary directory of
its own as `TMPDIR` (`TMP`, `TEMP`), below `vtest-tests-out/tmp`, and removes it when the
test ends, also when it is killed for its timeout; so a test uses `TMPDIR`, never `/tmp`.
A run also fails when a new file or directory is in the checkout at its end (`left behind: PATH`);
only `build/`, `work/` and hidden files are not looked at.  A compile without `-o` writes to
the current directory: give it `-o`.  A script of `src/scripts/` removes its files on every
exit.  (`vtest SUITE` by itself writes below `build/`.)

## Generated-code speed

`vtest speed` is the standard benchmark set: 45 programs in eight groups, each built and linked by `v++`, run under
`perf stat` and compared with clang's and gcc's builds at the same level: the aim is to beat both.  All three levels take a few minutes on one core.  It
is not in CI: it needs perf and `src/scripts/fetch-testsuites.sh llvm-test-suite simdjson streamvbyte simdcomp`.
```
build/linux/src/vtest speed -O all -j 1       # or -O 0, 1, 2; -k memory: one group; -k lua: one program
build/linux/src/vtest speed -O 2 --vflags=-fvir-passes=-if-conversion   # without one pass: what it is worth
build/linux/src/vtest speed --bless           # measure clang and gcc again (the only mode that runs them)
```
It prints a line per program, v++ / clang and v++ / gcc in instructions and in cycles at each level (1.0: as fast,
higher: slower), and the geometric mean of each group, so that a gain in one does not hide a loss in another.

| Group | Work | Aimed at |
|---|---|---|
| `branches` | puzzles, game search, Dhrystone | branches, if-conversion, jump threading |
| `memory` | trees, lists, graph and channel routing | loads and stores, addresses, calls |
| `loops` | floating point over arrays, noise | unrolling, loop-invariant code, the vectorizer |
| `vectorizer` | five of TSVC's classes of loops | what the vectorizer finds by itself |
| `simd` | simdjson, StreamVByte, simdcomp (Daniel Lemire's) | vector builtins written by hand |
| `bits` | multi-word arithmetic, MD5, 3DES, RC4 | carries, rotates, byte stores, register pressure |
| `c++` | template abstraction, small objects, pairs of floats | inlining, aggregates, constant folding |
| `programs` | Lua, Ogg encoder, espresso, bc, PAQ8 | everything together |

- A case fails when its output differs from that of clang's build, or when it retires more instructions than its
  limit times clang's.  Dhrystone and the Adobe programs print nothing when they succeed: only their exit
  status is checked.  Lower a program's limits in the change that makes it faster.
- Cycles are printed and not judged: they move with the machine's load, and the references were measured on one
  machine.  gcc's side is not judged either.  Its C++ programs use its own library, libstdc++; the others libc++.
- Leaving out one pass at a time (`-fvir-passes=-NAME`, `-O2`, 2026-12-28): 58 of the 90 passes on VIR that can be
  left out move a program's instructions by 0.5 % or more, and none changes an output. These change no program, so
  the set says nothing about them: `address-sink` and `fold-constants` (only below `-O2`), `wide-stores` and
  `fused-chains` (AVX, FMA), `tail-recursion`, `sorted-table`, `unused-allocations`, `loop-entry-fold`,
  `vectorize-rest`. A pass with rows of several names (`simplify-again`) was left out in its first row alone.
- The references are x86-64's.  The `simd` programs fix their instruction set (AVX2, SSE4.1), so the counts do not
  depend on the machine; a C library that picks its `memcpy` by CPU still moves them a little.

## Code of large programs

`vtest code-size` compiles ten files of V8 at `-O2` and compares the code with clang's, by kind of instruction: all,
moves, frame accesses, conditional branches, jumps, calls, zero extensions, those that are only tested next, and calls
that report a failure.  A large program has no hot loop, so what `vtest speed` measures says little about it.
```
build/linux/src/vtest code-size -j 3          # -k scanner: one file
build/linux/src/vtest code-size --bless       # count clang's code again (the only mode that runs clang)
```
A file fails when it has more instructions than its limit times clang's; lower the limit in the change that makes
the code smaller.  The other kinds are printed and not judged.  It is not in CI, where it is skipped: the files are in
`work/testsuites/v8-units`, made from the V8 port's build tree (`packages/`): take a file's command from
`ninja -t commands obj/v8_base_without_compiler/NAME.o` (`v8_compiler/` for `block-instrumentation-phase`) and run it with `-E -o NAME.ii` for `-c -o NAME.o`.  Keep the
line markers (no `-P`): they say which code is a system header's.

## Selecting and running cases

vtest's options follow pytest's where they overlap:

- `-k EXPR`: case ids by substring, with `and`, `or`, `not`, parentheses.
- `-m EXPR`: cases by their `//% tags`.
- `-x`, `--maxfail N`, `--failed` (`--lf`), `--replay FILE`.
- `-j N` (or `-n N`): parallel jobs.  The machine is shared: `-j 6` for long runs.
- `-O L`: the optimization level (C suites default to `-O2`; a code generation
  change runs `-O0` to `-O3`, as CI does).
- `--vflags 'F...'`: flags for vcc only, for example
  `--vflags '-fvir-verify -fvir-check'` (VIR's verifier and allocation check, as CI).
- `-v` a line per case, `-q` fewer, `-r fs` a short summary, `--durations N`.
- `--collect-only` (`--co`) lists the cases; with `--why` also the dropped ones and why.
- `--keep`, `-d OUTDIR`: keep the build files.  Failed cases are written to
  `build/vtest-failed/` below the current directory (never commit it).
- `--junit FILE`, `--record DIR`: reports.  `--list-runs`, `--show ID`,
  `--rerun ID` work on the recorded run archive.

## Expectations and `--bless`

A case passes when its result matches what is checked in next to it:

- run suites (`vcc`, `gcc`, `tcc`, `cxx-run`, `abi`, `eh`, ...): `NAME.expect`
  (exit status and stdout); `cxx-run` at `-O0` also `NAME.symbols`, the
  object's defined symbols as clang `-O0` makes them.
- macOS differences: `NAME.darwin.expect`, read before the arm64 one.
- Windows differences: `NAME.windows.expect`, for a right answer that Microsoft's
  ABI or library makes another one (`-O 1 --msvc-root DIR --bless` writes it).
- arm64 differences: `NAME.aarch64.expect`, `.aarch64.symbols`, and
  `when=arch:aarch64` in an `xfail` or `skip`.
- C++ editions, in `libcxx`: `when=std:20` in an `xfail`.
- `diag`: `NAME.stderr` snapshots (text, JSON, SARIF).
- shape suites (`asm-shape`, `vir-shape`, `vir-vectorize`): `CHECK`-style lines
  inside the source.
- clang-derived facts (`sema`, `x86-intrinsics`, `vas-obj`, ...): TSVs,
  hashes or objects recorded by `vtest --snapshot NAME`, a developer-only step
  that is the one place clang runs.

`--bless` rewrites the expectations of the selected cases from vcc's output.
Review the diff before committing it: a bless is a claim that the new output
is right.

## Writing a test

Most new tests are a source file in an existing suite's directory under
[src/test/](../src/test/README.md) plus its `.expect`:

```c
//% test run
//% tags bitfield
//% requires abi=lp64
//% parametrize (w)
//%   7
//%   31
//% flags -DWIDTH=${w}
//% xfail bug=#1825 when=opt:0
#include <stdio.h>
int main(void) { printf("%d\n", WIDTH); return 0; }
```

The `//%` directives ([src/bin/vtest/directive.h](../src/bin/vtest/directive.h),
[SEP-3.md](SEP-3.md)) are `test` (compile, run or syntax), `tags`,
`parametrize` (one row per indented `//%` line), `requires` (`os`, `arch`,
`abi`, `opt`), `units` (more sources of one program), `flags`, `xfail`
and `skip`.  In C90 code and in a source that is not ours write `/*% ... */`.
An unknown key or a malformed row is an error with its line.  Older files use
one-line forms that still work: `vcc-flags:`, `vcc-args:`, `vcc-stdin:`,
`vcc-timeout:`, `vcc-requires:`, `vcc-xfail:` and `cxx-run-flags:`,
`cxx-run-units:`, `cxx-run-requires:`, `cxx-run-xfail:`.

Then run it and write its expectation:

```sh
build/linux/src/vtest src/test/vcc/my-test.c --bless
```

Rules:

- **An xfail names a bug.**  It points at its issue (`bug=#1825`); when the bug is
  fixed the case XPASSes, which is an error, so the fix removes the marker in
  the same commit.  What vcc leaves out on purpose, as clang does, says so with
  `why=TEXT` instead of a bug.  With `stage=` it covers a failure there alone;
  without, any but a signal and a timeout.
- **A skip runs nothing, so nothing tells when it is needed no more.**  It is
  for a test that can say nothing here (another CPU, an output that differs
  each run); what fails the same way each run is an `xfail`.
- **No lists of known failures or skips**, and no baseline of them: the test says it, in its
  first line.  `vtest --list-xfails [TEXT...]` finds them all: `--list-xfails '#2136'` those
  of an issue, `--list-xfails win64` those of a target.
- **A codegen change gets a test that fails without it** (`asm-shape`,
  `vir-shape` or a run test), in the same PR.
- **No new harness in Python or shell.**  A new kind of test is a
  `suite-NAME.cpp` in `src/bin/vtest/` and a `vcc_test()` line in
  `src/tests.cmake`.  No new environment variables: a switch is an option in
  `Options` (`src/bin/vtest/suite.h`).

## Source checks and generators

```sh
build/linux/src/vtest --check all          # every source check (layering, std headers, nullptr, spec refs, names, lint, ...)
build/linux/src/vtest --check NAME --selftest   # a check's own fixtures (src/test/check/NAME)
build/linux/src/vtest --gen NAME --check   # a generated file is current (diagids, semantic-views, syntax-views, ...)
```

The pre-commit hook and CI's `format-lint` job run them on changed files.

## Other targets

- **arm64 Linux:** the same suites; natively on an arm64 host, on an Apple
  Silicon Mac in a virtual machine ([vm.sh](../src/scripts/env/linux/vm.sh)),
  or on x86-64 with `--qemu` (needs `qemu-aarch64` and an aarch64 sysroot).
- **WebAssembly (wasm32, wasm64):** `vtest SUITE --target wasm32|wasm64` for the
  suites that build and run programs.  The programs are
  `wasmNN-unknown-emscripten` standalone modules, linked against the
  emscripten sysroot in `work/emscripten` and run by `work/node`, a shard's
  modules in one node process (`src/test/rt/wasm-run.mjs`);
  `src/scripts/fetch-testsuites.sh emscripten node` fetches both.  `--linker
  wasm-ld` links with LLVM's linker until vlink has `-m wasm32|wasm64`.  A
  test filters itself with the usual lines (`when=os:emscripten`,
  `when=arch:wasm32`, `requires abi=lp64`), and `NAME.wasm32.expect` /
  `NAME.wasm64.expect` hold another right answer.  `vtest wasm-runtime` tests
  the sysroot, the link line and the launcher on objects clang compiled
  ([PLAN-wasm.md](PLAN-wasm.md) W3).
- **Windows MSVC target:** `vtest cxx-run --msvc-root DIR` under Wine, or
  `vtest --tests -L windows` when configuring found msvc-wine
  ([PLAN-msvc.md](PLAN-msvc.md)).
- **Sanitizers:** `cmake --build --preset vcc-asan` (or `vcc-tsan`), then the
  same vtest from `build/linux/src-asan/`.
- **Real projects** (SQLite, Stockfish, OpenTTD, V8, PostgreSQL, Skia, and Lemire's 13 SIMD
  libraries, `packages/library-tests.cmake`): always through
  vcpkg, `vtest --tests --preset packages`.  Each is a port in `packages/ports/`
  that builds with `v++` and runs the project's own tests.  There are no per-project
  build scripts and no hand-made trees; a project without a port gets one
  ([HOWTO-project-bringup.md](HOWTO-project-bringup.md)).

## Suites by area

`vtest --help` is the full list.  The main ones:

| Area | Suites |
| --- | --- |
| C programs | `vcc` (ours), `gcc`, `gcc-dg`, `gcc-execute`, `tcc`, `inline`, `alias`, `bitint`, `atomic`, `volatile`, `stress` |
| C++ | `cxx-run`, `sema`, `sema-growth`, `cxx-spec`, `cxx-abi`, `cxx-mangle`, `cxx-mangle-unit`, `cxx-depfile`, `cxx-modules`, `cxx-modules-refused`, `cxx-include-guard`, `cxx-debug-lines`, `cxx-target` |
| ABI and exceptions | `abi`, `cxx-abi`, `eh`, `eh-lsda`, `bflayout`, `ldconst` |
| Run-time library and headers | `own-toolchain`, `cxx-library` (vroom's own C++ library: each program in every edition), `libcxx` (libc++'s tests of the standard on that library, in C++17 and C++20; x86-64 Linux), `arm-headers` (arm64), `a64features`, `x86-headers` (x86-64) |
| VIR and optimization | `vir`, `vir-shape`, `vir-vectorize`, `vir-equiv`, `vir-equiv-a64`, `vir-roundtrip`, `unit-reread`, `vir-run-check`, `vir-mutate`, `vir-slots`, `vir-random`, `asm-shape`, `asm-random`, `opt-debug` |
| x86-64 | `x86-headers`, `x86-intrinsics`, `x86-intrinsics-cxx`, `x86features`, `x86target`, `x86-leaf-frame`, `vir-x86`, `interrupt`, `host-dispatch` |
| Assembler and linker | `vas-obj`, `vas-obj-wasm`, `vlink-dyn`, `vlink-opts`, `vlink-bad`, `vlink-pe-bad`, `vlink-wasm`, `vlink-msvc-cmdline`, `pic` |
| Debug info | `dwarf`, `cfi`, `debug-info`, `debug-values`, `debug-coverage` |
| Diagnostics and driver | `diag`, `explain`, `onboarding`, `contracts`, `builtin-consistency` |
| vtest itself | `vtest-self` (src/test/vtest) |


## How a run suite works

One build, one run, never a process per test.  A suite is a file
`src/bin/vtest/suite-NAME.cpp`: it collects cases (what the host can run, the
directives, what is dropped and why), compiles and links them all in one process
with vcc's driver and vlink, runs the images in shards and judges them against
the `NAME.expect` files.  No other compiler runs.

## Command reference

`vtest` is `build/linux/src/vtest`.  The Python scripts left compare against clang
or drive something a vtest suite cannot; they are run by hand.

```
build/linux/src/vtest --tests -L windows   # src/test/cxx/run for x86_64-pc-windows-msvc on x86-64 Linux, registered when configuring (`cmake --preset vcc`) finds Wine and an msvc-wine install (its msvcenv.sh on PATH, or -DVCC_MSVC_ROOT=DIR); by hand: `vtest cxx-run --msvc-root DIR` (vccrt.lib is `--target vccrt-msvc`); no known failures: a program of a feature the target lacks says `cxx-run-requires: os!=windows`
build/linux/src/vtest --tests --preset packages   # (the vcc preset leaves them out: they are slow) real projects through vcpkg (packages/: manifest pinned by builtin-baseline, overlay ports and triplets, x64|arm64-linux-vcc = v++; wasm32|wasm64-emscripten-vcc = emcc with v++ as its clang and vlink as its wasm-ld, registered when work/emscripten exists unpruned: `-R emscripten`; no clang build): sqlite3, stockfish, openttd and v8 installed by v++, then run (stockfish's `bench` node count is checked against clang's, pinned in packages/tests.cmake).  Needs a vcpkg checkout (VCPKG_ROOT or work/vcpkg: `git clone https://github.com/microsoft/vcpkg work/vcpkg && work/vcpkg/bootstrap-vcpkg.sh -disableMetrics`); a new project is a port (ports/NAME) and a line in packages/tests.cmake; doc/HOWTO-project-bringup.md
cmake --preset release && cmake --build --preset release   # the tools with ThinLTO -> build/release/src: for releases and for benchmarks against other compilers (C++ about a quarter faster than the vcc preset's, same objects; doc/BUILDING.md)
cmake --preset vcc -DVCC_LTO=-flto=thin   # any cache option of src/CMakeLists.txt (VCC_PGO, VCC_HOST_CPU, VCC_WERROR, VCC_CCACHE=OFF, ...); nothing is read from the environment
build/linux/src/vtest --check layering   # a module includes only the modules below it, by their headers in src/include/; no I/O in common/ (doc/PLAN-layering.md); an include still to be taken out says `/* layering: ... */` on its line (<1 s)
build/linux/src/vtest --check std-headers   # no C++ library header outside the allowlist (doc/RESEARCH-std-freestanding.md; <0.1 s); `vtest --check all` runs every source check, `vtest --check NAME --selftest` its fixtures (src/test/check/NAME)
vtest --check host-portability [--check] [-v]   # what keeps the sources buildable by MSVC (doc/PLAN-msvc-host.md): text rules per construct and host name, ENFORCED ones fail --check, the rest are the to-do list; the AST rules are the custom-win-* checks of .clang-tidy (<1 s)
src/scripts/vcc-diff.py ref -j 6          # clang -E references (once, ~1 min)
src/scripts/vcc-diff.py cmp -j 6 --kernel # preprocessor parity, kernel TUs
src/scripts/vcc-diff.py cmp -j 6          # ... including host tools (scripts/)
src/scripts/vcc-diff.py dm -j 6           # -dM byte for byte vs clang, C TUs (~40 s)
src/scripts/vcc-diff.py deps -j 6         # -M and -MM -MP -MQ byte for byte vs clang (~80 s)
src/scripts/vcc-diff.py hdr -j 6          # -H include tree vs clang (~60 s)
src/scripts/vcc-diff.py dd -j 6           # -dD: the #define/#undef lines in order vs clang (~60 s)
src/scripts/vcc-diff.py text -j 6         # -E -P byte for byte vs the references (spacing, lines)
src/scripts/vcc-diff.py textc -j 6        # the same with -C (comments), clang run alongside (~2 min)
src/scripts/vcc-diff.py lines -j 6        # -E without -P: line markers byte for byte, clang alongside (~2 min)
src/scripts/vcc-sema.py run -j 6          # v++ -fsyntax-only on every C TU
src/scripts/vcc-sema.py batch -j 6        # the same in one v++ --batch process: ~3 s instead of ~35 s
src/scripts/vcc-sema.py layout -j 6       # layouts/constants/decl types checked by clang (~70 s)
build/linux/src/vtest vlink-msvc-cmdline   # vlink in link.exe mode on small MSVC-target objects; the PE headers are read in process (<1 s)
build/linux/src/vtest msvc-run | gcc-directives   # the MSVC job's cxx/run selection and verdict (`vtest --msvc-run emit|emit-arm64|run|judge`, doc/PLAN-msvc.md), the DejaGnu subset the GCC suites collect with (<1 s)
build/linux/src/vtest cfi     # -fasynchronous-unwind-tables over src/test/vcc and gcc-torture: .eh_frame per function (llvm-dwarfdump, llvm-nm), .text unchanged (~5 s; Python ~16 s)
build/linux/src/vtest dwarf   # -g line tables, aarch64 and x86-64 Linux over src/test/vcc and gcc-torture: dwarfdump --verify, .text unchanged, -c = assembling -S in process (~8 s; needs llvm-dwarfdump)
build/linux/src/vtest onboarding   # 25 beginner C repair stories, x86-64 and arm64 targets: exact messages, JSON contracts, known gaps (src/test/onboarding; <0.1 s)
build/linux/src/vtest vlink-bad   # corrupt objects/archives (src/test/vlink-bad): vlink, vobjcopy, vnm in process fail cleanly; under ASan: the asan CI job (<0.1 s)
build/linux/src/vtest vlink-wasm   # WebAssembly links against wasm-ld 24's recorded answers (src/test/vlink-wasm: cases.txt, clang's objects, NAME.expect with what a loader sees of the module, or the failure and what its messages hold; --bless) and corrupt objects and archives (bad-*), in process (<0.1 s)
build/linux/src/vtest vlink-opts   # vlink's options against ld.lld's answers (src/test/vlink-opts: inputs and lld's image hashes, program headers, stderr checked in; in process, <0.2 s)
build/linux/src/vtest vlink-dyn  # x86-64 dynamic executables against glibc: PIE, no-PIE, -z now, -fPIC, -rdynamic --gc-sections; outputs src/test/vlink-dyn/*.expected (<1 s)
build/linux/src/vtest interrupt|host-dispatch|x86features|x86target|opt-debug|x86-leaf-frame|vir-x86|switch-bitsets|constant-control|slot-observable|opt-rules-compile   # x86-64 and codegen contracts, in process, native programs linked by vlink against glibc (each <1 s)
src/scripts/vlink-macho.py --base DIR      # vld's Mach-O linker vs a base build: 80 test programs linked, compared, run (macOS, ~1 min)
build/linux/src/vtest vlink-pe-bad   # corrupt COFF objects/archives/import records (src/test/vlink-pe-bad, 533 inputs written at collection): vlink -m i386pep links or fails with an error, in process; asan CI job (<0.2 s)
build/linux/src/task-test           # port/task.cpp: the pool and budget (also under TSan, <1 s)
build/linux/src/vtest pic         # GOT and TLS relocations and symbols per -fno-pic/-fPIE/-fPIC (clang's, checked in: src/test/pic/*.expect, <0.1 s)
build/linux/src/vtest --tests -R unit-common   # src/common and src/port unit tests (src/test/common, CMake targets unit-common-*, host compiler, ASan+UBSan; the ones with threads under TSan too, unit-common-*-tsan)
build/linux/src/vtest vir -j 6    # VIR: parser/printer round trip, verifier rules, canon, dominators, generated exposure cases (src/test/vir, in process, 0.5 s)
build/linux/src/vtest bitint -j 6 [-O L]   # wide _BitInt operations, float conversions, constants, _ExtInt, C90 modes and the calling convention, vcc caller and callee, run natively (src/test/bitint/generated: expected values checked in; 0.2 s)
build/linux/src/vtest contracts   # wide-integer constraints, declaration-cache snapshots, _ExtInt warnings, C90 digraph/stdin/batch contracts, both targets (0.1 s)
build/linux/src/vtest atomic    # src/test/atomic: whole-object atomics with threads and libatomic, native (<0.1 s)
build/linux/src/vtest abi        # src/test/abi: caller and callee by vcc, run natively, output = clang x clang's (checked in; 0.1 s); suite cxx-abi: src/test/cxx/abi (the abi-cxx-x86_64 ones)
build/linux/src/vtest eh -j 6 [-O L]   # src/test/eh: exceptions through vcc's C and C++ frames with the system libstdc++ unwinder, native (0.1 s)
build/linux/src/vtest asm-shape      # src/test/asm-shape: C in, assembly checked (WITH/TEXT/MATCH/ORDER lines), x86-64 and arm64 (<1 s)
build/linux/src/vtest asm-random -O 2   # 48 random programs of inline asm constraint shapes as C and C++, self-checking; --set asm-random.programs=N, --set asm-random.seed=N, --qemu for arm64; `vtest --gen asm-shapes x86-64 SEED` prints one (<2 s)
build/linux/src/vtest vir-vectorize   # src/test/vectorize: C in, -O3 VIR checked per function (VECTOR, SCALAR, XFAIL), x86-64 and arm64 (<1 s)
build/linux/src-asan/vtest vir-mutate --set vir-mutate.mutants=3000   # random mutants of those units: virtest never crashes (a few seconds)
build/linux/src/vtest vcc|gcc|tcc|inline|alias|abi|cxx-abi|eh|bitint|atomic|cxx-run -j 6 [-O L]   # the same suites for the arm64 Linux target: on an arm64 host natively (images linked by ld.lld against glibc, run directly, no qemu), on x86-64 with --qemu (needs qemu-aarch64, the cross sysroot /usr/aarch64-linux-gnu or --qemu-sysroot DIR, ld.lld; run by `qemu-aarch64 -cpu max -L SYSROOT`); NAME.aarch64.expect / .aarch64.symbols hold what differs from x86-64's; `--bless` on an arm64 target writes only those
build/linux/src/vtest vcc -j 6   # our own regression tests (src/test/vcc), ~1 s; also gcc, tcc, inline, alias (x86-64 and arm64 Linux, glibc)
build/linux/src/vtest vcc -j 6 -O 1   # vcc at another level (default -O2; -O2 up the vectorizer)
build/linux/src/vtest vcc -j 6 -O 3 --vflags '-fvir-verify -fvir-check'   # ... with flags for vcc alone (VIR's verifier and allocation check, as CI)
                                    # VCC_CFLAGS=... reaches only the Python runner (src/scripts/vcc-ctests.py)
vtest eh -j 6 [-O L]          # src/test/eh: exceptions through vcc's C frames (cleanup variables, -fexceptions) and the C++ tests, built and run natively with libstdc++ (arm64 hosts natively; --qemu elsewhere)
build/linux/src/vtest volatile|explain|vtest-self   # volatile loads/stores kept one for one at -O1..-O3 (src/test/volatile, 5 known mismatches listed in suite-volatile.cpp), the `vcc --explain` pages (doc/diag: the wrong example gives the id, the fixed one nothing), vtest's own build and run (src/test/vtest); `vtest --tests -R vir-alloc`: viralloc on each src/test/vir-alloc/*.vir (expected dump, register-count sweep and, with `; MUTANTS: yes`, broken allocations the checker must all catch)
vtest eh-lsda [-O L]          # the C++ tests' .gcc_except_table at -O0 as structure (handlers per function) = clang++'s (src/test/eh/NAME.lsda, `vtest --snapshot eh-lsda` retakes them), and the `// eh-prebuilt:` / `// eh-refused:` -fvir-report markers (<1 s)
build/linux/src/vtest stress -j 6 [-k v++/]   # pathological inputs fail cleanly
src/scripts/cxx-pp.py -j 6 [-v] [PAT]     # C++ front end phase 4 (v++ -fcxx-dump=tokens) vs clang -cc1 on clang's Preprocessor tests: tokens, diagnostics, -dM (~2 min)
build/linux/src/vtest cxx-run -j 6 [-O 0|1|2|3] [-k PAT] [--bless]   # src/test/cxx/run built by vcc's driver and vlink in one process, run, judged against NAME.expect (exit status, stdout) and, at -O0, NAME.symbols (the object's defined symbols = clang -O0's); no clang at test time; /* cxx-run-flags: F */, cxx-run-units, cxx-run-requires: cpu=, os=, os!=; `vtest --tests -L vtest` runs it at -O0..3, at -O0 with --set regions.check=1 and at -O1 with -fcxx-check-released-syntax (~4 s a level)
build/linux/src/vtest sema   # clang's C++20 tests and ours (src/test/cxx/sema): the lines with an error against those the test names, in clang's expected-error comments and in our markers `/*% error */`, `/*% may error */`, `/*% xfail bug=#N */` and `/*% differs why=... */` (suite-sema.cpp); a marker that is needed no more fails
build/linux/src/vtest cxx-depfile   # C++ -MD/-MMD/-MP depfiles vs clang++'s (checked in: src/test/cxx/depfile), the job run from another directory (<0.1 s)
cmake --build --preset vcc --target compile-commands   # build/linux/src/compile_commands.json: every compile of vcc
build/linux/src/vtest cxx-include-guard   # the C++ preprocessor's multiple-include guard skip: src/test/cxx/include-guard, tokens and diagnostics = clang -E -P's (main.expect, checked in; <0.1 s)
build/linux/src/vtest debug-info   # -g's function signatures, C types and inlined calls (src/test/debug-info, expectations = clang's, checked in; llvm-dwarfdump; <0.2 s)
build/linux/src/vtest debug-values   # the values gdb prints from -g programs (src/test/debug-info "PRINT", expectations = clang's, checked in); vcc objects linked in process; needs gdb (<1 s)
build/linux/src/vtest debug-coverage   # how much of its function -g -O2 locates each variable for (src/test/debug-coverage floors, llvm-dwarfdump; <0.1 s)
build/linux/src/vtest cxx-debug-lines   # C++ -g line tables: the marked lines of src/test/cxx/debug-lines have rows (also -fvir-cxx=only), functions = subprograms, dwarfdump --verify (llvm-dwarfdump; <0.1 s)
build/linux/src/vtest cxx-modules [-O 0123] [-k PAT]   # programs of C++20 module units (src/test/cxx/modules, a directory each: the .cppm files in name order, then the .cpp ones), built and run natively
build/linux/src/vtest cxx-modules-refused [--bless]   # what importing refuses (src/test/cxx/modules-refused): main.cpp's diagnostics
build/linux/src/vtest cxx-mangle-unit [-k PAT] # the mangler's unit tests (src/test/cxx/mangle, a file per ABI section): every `// MANGLE: SYMBOL` in v++ -c's object (<2 s)
build/linux/src/vtest own-toolchain [-O L]   # a system without GCC and clang: programs compiled, linked and run with libc, libc++ and our own headers and libvcc.a alone; ends with what is not ours yet (x86-64 and arm64 Linux, there also under --qemu with a sysroot that has libc++.a; each header of libc and libc++ alone; needs libc++.a; 10 s)
build/linux/src/vtest cxx-mangle   # clang's Itanium mangling tests, the passing files, against clang's symbols (src/test/cxx/mangle-clang; needs fetch-testsuites.sh llvm)
vtest --check syntax-audit [--casts]  # each reinterpret_cast/const_cast of the front end has a "name: why" comment (--casts: only that, as in CI); clang-tidy custom checks (src/frontend/cplusplus/syntax-audit.clang-tidy): an element's index() as a condition, a view stored in a field, a child read by position (n[0]) in the mangler (~2 s; the net behind them is -DVCC_CHECK_SYNTAX_VIEWS in cxx-run)
vtest --check spec-refs [--rules CLAUSE]   # citations, quoted grammar, [abi:...] labels, [ext:NAME] and ext/grammar.h's productions; rules quoted per clause (<1 s)
build/linux/src/vtest cxx-spec [-k PAT] # vcc against the standard's own verdicts on its examples (work/spec/conformance-examples, the verdict lines in src/test/cxx/spec/n4861, doc/PLAN-spec-examples.md): every one must be right (~3 s)
vtest --gen spec-examples [--draft D]; src/tools/gen-spec-examples.py [--draft D] [--check]   # work/spec/cxx-spec's examples (the first writes the tests, no clang; the second chooses wrappings with clang++-23): src/bin/vtest/spec-examples-D-data.h and UNEXTRACTED.md in src/test/cxx/spec/D (clang++-23 picks only the wrapping, ~45 s); --render: the tests into work/spec/conformance-examples (no clang; fetch-testsuites.sh spec does it)
vtest --check cxx-spec-anchors --check   # no analysis function of 40+ lines without a [label], no comment on clang's behaviour without [ext:]/[impl.] (<1 s)
build/linux/src/vtest --check cxx-record-writers   # sema's owned records are written by their owner alone (doc/STYLE-sema.md) (<1 s)
build/linux/src/vtest --check arenas   # no bump allocator written by hand (the linked header of its blocks): common/region.h (over reserved address space) and common/block-arena.h (takes blocks as it fills); exceptions in src/bin/vtest/check-arenas.cpp (<1 s)
build/linux/src/vtest --check arrays   # no array grown by hand (realloc, a capacity that doubles): common/vector.h has the only one; the exceptions, each with how many and why, are in src/bin/vtest/check-arrays.cpp (<1 s)
build/linux/src/vtest --check buffers   # no byte or text buffer written by hand (a structure of a char or uint8_t pointer and a capacity) and no loop over short writes: common/buffer.h and port/file.h's file_write_all; exceptions in src/bin/vtest/check-buffers.cpp (<1 s)
build/linux/src/vtest --check bytes   # no value stored a byte at a time in a loop, rounded up to a multiple or written as LEB128 by hand: common/bytes.h and common/leb128.h; exceptions in src/bin/vtest/check-bytes.cpp (<1 s)
build/linux/src/vtest --check hash-tables   # no hash table written by hand (a probe's step, a slot or bucket chosen by a hash): common/hash-table.h has the only ones; the exceptions, each with how many and why, are in src/bin/vtest/check-hash-tables.cpp (<1 s)
build/linux/src/vtest --check hashes   # no hash function written by hand (the multipliers and seeds of the known ones): common/hash.h; exceptions in src/bin/vtest/check-hashes.cpp (<1 s)
build/linux/src/vtest --check environment   # no environment variable of our own: only what GCC, clang and the system define, listed in src/bin/vtest/check-environment.cpp, in C++ and CMake; a name that nothing reads any more leaves its list (<1 s)
build/linux/src/vtest --check cxx-nullptr [--check]   # no nullptr in the C++ front end, generated .inc files included (only optional.h, owned.h, stable-array.h and the nullptr type excepted): absence is Optional, an empty run CheckedSpan, an absent string "" (<1 s)
vtest --check syntax-conformance -j 6 [--suites]   # the C++ syntax tree against the grammar the views are generated from (vtest --gen syntax-views --check: syntax-views.h, syntax-view-declarations.h and dump/syntax-conformance-tables.h current); --suites adds clang's C++ tests (<2 s, ~10 s)
src/scripts/itanium-abi.py [--check]      # work/spec/itanium-abi-index.md from the fetched ABI (fetch-testsuites.sh itanium-abi); section text in work/itanium-abi/
build/linux/src/vtest diag [-k PATTERN]   # test/diag: vcc's .stderr snapshots, ids, JSON/SARIF/narrated files, --fix, in process (<0.1 s; --bless rewrites the files of a changed message: review the diff; also cases with /* diag-vxx-flags: --lint */ for `lint_naming`)
vtest --gen diagids [--check]         # diag/diagnostic-ids.h regenerated from the sources (the diagnostic calls' format literals, `->id = "..."`, src/bin/vtest/clang-diagnostics-data.h, the table as it stands), no clang; --check: sorted, unique, every DFMT id a DID, every format has a row, regenerating gives the file (<1 s)
vtest --snapshot diagids              # developer-only: src/scripts/clangdiag.py names records clang's Diagnostic*.td (src/scripts/clangdiag.py fetch) in src/bin/vtest/clang-diagnostics-data.h; then vtest --gen diagids
v++ ... -fdiagnostics-add-output=html:file=F   # a standalone page of the TU's diagnostics, vcc style in colour
v++ -fdiagnostics-style=vcc|clang|narrated -fdiagnostics-text-art-charset=ascii|unicode   # text styles (vcc default)
src/scripts/fetch-testsuites.sh [NAME]    # external suites -> work/testsuites (clang, gcc, c-testsuite, ...; ~30 s)
src/scripts/vcc-builtins.py [-v]          # clang builtins unknown to vcc, __has_builtin differences (<1 s)
build/linux/src/vtest builtin-consistency # vcc only: per builtin in the C table, __has_builtin, a typed call, -c at -O0..2 and constant folding in C and C++ on arm64 and x86-64; no violation beyond the suite's `known_gaps` (~1.5 s)
src/scripts/clangdiag.py fetch|stats      # clang's Diagnostic*.td -> work/clang-td/VER/ (once); counts per language
src/tools/gen-explain.py [--check]      # command/clang-explain-pages.h from doc/diag/*.md (vcc --explain ID)
build/linux/src/viralloc --sweep F.vir # VIR register allocation (vir/register-allocation.cpp) on a synthetic target: dump + counters, checker at every register count
build/linux/src/vtest bflayout   # bit-field record layouts: v++'s --vcc-layout-checks claims (clang-verified once, checked in: src/test/bflayout, <0.1 s)
build/linux/src/vtest ldconst    # long double literals and folds: the arrays' bytes = clang's (checked in: src/test/ldconst; aarch64 and x86-64 Linux, <0.1 s; the mingw -S text variant is gone)
src/scripts/vcc-diff.py MODE -j 6 --win64 # any mode on one TU per MinGW-w64 header (+ flag variants) for x86_64-w64-mingw32 (cmp ~15 s; ref once ~1 min)
src/scripts/vcc-sema.py run|layout -j 6 --win64   # the same TUs: -fsyntax-only, layout claims checked by clang (layout ~5 min)
src/tools/gen-win64data.sh          # Windows x64's predefines, -dD order from clang (include/frontend/pp/predef-data-win64.h)
build/linux/src/vtest arm-headers [-O L]   # the same for src/headers/arm-intrinsics.txt (<arm_neon.h>, <arm_acle.h>), on an arm64 host or with --qemu; digests: src/test/a64intrinsics/header-digests.txt (GCC's headers, taken once)
build/linux/src/vtest x86-headers [-O L]   # the intrinsics of src/headers/x86-intrinsics.txt through our own headers, from C and C++, one program for each target feature: digests of the results against src/test/x86intrinsics/header-digests.txt (clang's and GCC's headers, taken once); the programs stay in build/vtest-x86-headers-O<L>
build/linux/src/vtest x86-intrinsics[-cxx] [-O L] [-k PAT] [--cpu-mask F,G] [--cpu-claim F] [--break trap|hang]   # features come from cpuid/xgetbv (host-cpu.h): a builtin whose feature the host lacks is only compiled and counted in the summary; a signal or hang fails that builtin by name; --cpu-mask pretends features absent, --cpu-claim present, --break tests the watchdog; every builtin of the x86 instruction and stencil tables, v++'s result vs clang's hash (src/test/x86intrinsics/clang-hashes.txt, taken once; --set x86-intrinsics.stride=N: every Nth; -cxx: as C++, every 10th; ~5-10 s; builtins the host cannot run are only compiled).  A builtin that is one instruction: add its feature to X86_FEATURES (tools/gen-builtin-registrations.py); a mnemonic or form it lacks: arch/x64/as, arch/x64/codegen/simd.cpp; a new row needs a line in the hashes file (--set x86-intrinsics.dump=DIR writes the programs for clang)
src/tools/gen-x86stencils.py        # the x86 builtins as clang's machine code (frontend/x86-stencil-names.h, arch/x64/codegen/x86-stencils.h; needs clang 23, llvm-objdump-23 and `cmake --build --preset vcc` for the .td reader; ~20 s)
src/scripts/vcc-f80.sh [N]                # x87 long double folding (include/common/softfloat.h) vs this x86-64 host's FPU (~3 s)
cmake --preset vbuild && cmake --build --preset vbuild   # vbuild (ThinLTO, its own tree), the drop-in ninja (doc/PLAN-build.md); -d report=F: per-edge time and memory, -t classify
python3 src/scripts/boot-test.py --kernel work/build-X/arch/arm64/boot/Image --timeout 60   # boots Debian
build/linux/src/vtest --check type-names [FILE...]   # types and enumerators are CamelCase (pre-commit and CI; <5 s)
build/linux/src/vtest gcc|tcc|inline|alias [-O L] [--vflags F] [-j N] [-k PAT]   # the C suites natively (x86-64 Linux): no clang; expectations are NAME.expect files (tcc: NAME.vcc.expect), what fails or is skipped says so in its first line; every level ~2 s
build/linux/src/vtest gcc-dg|gcc-execute -O 0   # GCC's gcc.dg run + torture and torture execute ieee/builtins (work/testsuites/gcc: src/scripts/fetch-testsuites.sh gcc; dropped with a reason when absent); a test that is known to fail has a copy in src/test/gcc-dg or src/test/gcc-execute, which runs in its place and says why in its first line; expectations are there too
src/scripts/fetch-testsuites.sh llvm-mingw # the pinned MinGW-w64 sysroot (UCRT) -> work/llvm-mingw (SHA-256 checked; no-op when there)
v++ --target=x86_64-w64-mingw32 --sysroot=S -v x.c -o x.exe   # compile and link with vlink + libvccrt.a; -v prints the link line (WIN5/WIN8)
build/linux/src/vtest vir-shape [-k PAT] # src/test/vir-shape: per builder pass, C in, VIR after canon checked (CHECK/CHECK-NEXT/CHECK-NOT/COUNT), verifier after every pass, checks must fail with the row left out (<5 s)
build/linux/src/vtest vir-roundtrip|vir-roundtrip-x86 [-O L]   # the fewest sources that cover every (op, type, flags) triple (`vir-roundtrip-corpus-*.h`; `--full`: all of them, `--coverage FILE -j 1` regenerates the list), as -fvir-dump-after units, read back by virtest and run in its interpreter before/after `compact,redundant-extensions` (in process, ~1 s); --set vir-roundtrip.after=PASS, --set vir-roundtrip.save=DIR (the corpus of `virtest --equiv`)
build/linux/src/vtest vir-random [--full]   # random functions with branches, loops, vectors and memory run in VIR's interpreter before and after every pass: -O2's order, shuffled orders, each pass alone (a pass that changes none of them fails); --set vir-random.seed=N: others (nightly); ~20 s of CPU
build/linux/src/vtest vir-equiv|vir-equiv-a64 [-O L] [-k PAT]   # every row of the pass table: the C and C++ suites' functions run in VIR's interpreter before and after each row that changed them, 0 may differ; a full vir-equiv run fails for a row nothing exercises (add a src/test/vir-shape source); ~10 s a level; CI's `passes` job
v++ -O2 -fvir-dump-after=all -fvir-dump-only -S -o /dev/null F.c 2> d; virtest --equiv-dump d   # ... of one file: the function, the pass and both logs
virtest --rules > d; virtest --equiv-dump d   # small functions for each of the simplifier's rules, before and after it; `virprove d` proves them (PLAN-vir-alive2.md)
virtest --equiv [--passes A,B] [--seeds N] FILE... | --run [--args X,Y] FILE   # VIR's interpreter (vir/interpret.cpp, SPEC-vir.md 13): before/after the passes on N seeds; --run prints a function's log
vtest vir-run-check -j 6 [-O L]   # the interpreter against compiled code: each suite function it runs without outside memory or calls, called natively (arm64: on an arm64 host or --qemu) with the same arguments (~1 min)
build/linux/src/vtest vas-obj   # assembler objects = clang -c's, also with -g (SHA-256 and error lines checked in: NAME.s.object, NAME.s.g.object; src/test/vas-obj, <0.2 s)
build/linux/src/vtest vas-obj-wasm   # WebAssembly assembler objects = clang -c's (src/test/vas-obj/wasm32-*.s, wasm64-*.s; the first line has clang's flags), in process (<0.1 s)
```
Fast loop while iterating (cold numbers on a loaded machine, in brackets):
`vcc-sema.py batch` (3 s [33 s]), `vcc-diff.py batch --cmp --kernel` (3 s
[14 s]; `cmp` 16 s [40 s]: each reference's token-stream hash is kept in
`work/ppref/X.i.th`, keyed by its size and mtime, so a match lexes only our
side; `--vcc-cmp-nocache` compares in full), `vtest vcc -j 6` (5 s [32 s]: in process, x86-64) and
`vcc-sema.py layout` (clang only rechecks TUs whose claims changed;
`NOCACHE=1` rechecks all).  The batch modes share caches across TUs,
so before a commit also run the per-process `cmp` and `run`.  The C
suites run at `-O2`; a change to code generation also runs them at `-O0`,
`-O1` and `-O3`, as CI does.  Every function goes through VIR: what VIR
cannot compile is an error (there is no fallback).
GitHub issues list what is left before vcc is a production compiler, each with when it is done.  The vcc suite and stress tests mark known bugs
`xfail` with their issue; a fix that makes one pass turns it into an
XPASS error, so the same commit removes the marker.
Parity is a token-stream comparison (kind and spelling) of `clang -E -P`
against `v++`, both lexed by vcc's lexer.  A change to `frontend/pp/` or `frontend/lex/` is
only done when the parity run is fully green; a change to `frontend/cplusplus/c/` when both
vcc-sema.py runs are green (878/879: modpost.c lacks a generated header).

## Sanitizers
```
cmake --build --preset vcc-asan     # -fsanitize=address,undefined -> build/linux/src-asan/
cmake --build --preset vcc-tsan     # -fsanitize=thread            -> build/linux/src-tsan/
export UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1   # UB fails the TU
src/scripts/vcc-sema.py run -j 6 --bin-dir build/linux/src-asan       # any harness importing vcc-diff.py
src/scripts/vcc-diff.py batch -j 6 --cmp --kernel --bin-dir build/linux/src-tsan   # shared header cache, 6 threads
```
Both variants are `-O1 -g` with their own `obj/`; the normal build is
unchanged.  `--bin-dir DIR` (or `VCC_BIN=DIR`) picks the tools in every
harness that imports `vcc-diff.py`.  The big reservations (16 GB shared pp
region, 2 GB arenas, all MAP_NORESERVE) need no special handling; on Linux
(CI) run ASan with `ASAN_OPTIONS=detect_leaks=0` (LeakSanitizer is on by
default there; vcc exits with its arenas mapped) and the default 8 MB stack
(`ulimit -s unlimited` leaves `vstack_guard_low()` without a stack bottom).  A TSan batch takes
65-100 s (15-20x the normal build), an ASan suite 12-25 s.  The bump arenas are
poisoned in ASan builds (`include/common/asan.h`): `Region`
(`region.h`: lexer, preprocessor, assembler, object writer), the C front end's
heap, `BlockArena` (`block-arena.h`: vlink, VIR units, the Rust front end) and the
C++ front end's type and entity tables
(`stable-array.h`) keep a 1 MB window past the allocation point poisoned and
unpoison each allocation as it goes out; a reset or mark goes through
`vregion_truncate`, and a released job region is unpoisoned.  Not poisoned:
the text buffers (`text-buffer.h`), VIR's per-thread arrays and the C front
end's per-TU arrays, whose users grow them by index after their own capacity
check.  Contract that ASan checks: strings
handed to `vintern*`/`lex_file_get` must be readable 16 (or 8) bytes past their
length (`vintern_cstr` pads a literal).  No suppressions are needed today;
put any in a new `src/tsan.supp`, one reason per entry, and run with
`TSAN_OPTIONS=suppressions=$PWD/src/tsan.supp`.

## Fuzzing (`src/test/fuzz/`)
Targets build with Homebrew LLVM's libFuzzer and ASan+UBSan into
`build/linux/src/fuzz/` (`build/src/fuzz/` on macOS; without libFuzzer, `driver.c` gives the same command line
minus coverage feedback).
- `fuzz-lex`: lex_tokenize on raw bytes; checks token-array invariants, spelling,
  interning, NEON vs a scalar build of lex.c (`lexref.c`), buffer alignment.
- `fuzz-diag`: control bytes \x01 a source file; random records (spans,
  labels, fix-its, notes, help) through every style and output.
  `FUZZ_DIAG_PRINT=1` prints them.
- `fuzz-pp`: one in-memory TU served by `lex_file_get_hook`: main `\x01` a.h
  `\x01` b.h `\x01` sys/c.h, leading `\x02` for asm mode.
  `FUZZ_PP_PRINT=1` prints output and diagnostics.
- `fuzz-unwind` (x86-64 Linux): the contents of a CIE and an FDE, through the unwinder's
  reader of `.eh_frame` (`runtime/linux/unwind.c`).
```
cmake --build --preset vcc --target fuzz             # build the targets
mkdir -p build/linux/src/fuzz/corpus/pp   # seed it with a few headers; the corpus generator is gone
cd build/linux/src/fuzz && ./fuzz-pp -fork=2 -max_total_time=180 -dict=../../../src/test/fuzz/c.dict \
    -max_len=4096 -timeout=5 -artifact_prefix=art/ run-pp corpus/pp   # same for fuzz-lex
cmake --build --preset vcc --target fuzz-regress     # replay src/test/fuzz/regress/{lex,pp,diag,unwind}
cmake --build --preset vcc --target fuzz-diff        # v++ vs clang -E -P on regress + seeds
src/test/fuzz/pp-diff.py -j 4 --text DIR # ... byte for byte (spacing, indentation, blank lines)
src/test/fuzz/pp-diff.py -j 4 DIR...     # ... on any corpus; mismatches -> build/linux/src/fuzz/diff/
```
Keep runs to minutes with `-fork=2`.  Every fixed finding gets a minimal
input in `regress/lex` or `regress/pp`.
