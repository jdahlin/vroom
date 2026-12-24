# Testing vroom

Every test is registered with CTest in [src/tests.cmake](../src/tests.cmake)
(fast, checkout-only ones also in [src/ci-tests.cmake](../src/ci-tests.cmake)).
Almost all of them are suites of **vtest**, one C++ program
([src/bin/vtest/](../src/bin/vtest/)) that collects test cases, compiles them
with vcc's driver and vlink in one process, runs the images and judges them
against checked-in expectations.  No test runs clang: clang's answers are
recorded once and checked in ([PLAN-no-clang-in-tests.md](PLAN-no-clang-in-tests.md)).

## Quick start

```sh
cd src && cmake --preset vcc && cmake --build --preset vcc   # builds vtest with the rest
ctest --preset vcc -L fast -j 8                              # the fast set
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

## CTest or vtest?

| Use | When |
| --- | --- |
| `ctest --preset vcc` | everything registered, as CI groups it.  Labels: `fast`, `vtest`, `vir`, `x86`, `arm64`, `generic` (no `work/` corpora); presets `vir`, `x86`, `arm64`, `generic`, `checks`, `passes`, `asan`, `tsan`, `musl`, `macos`, `msvc` run one label.  `ctest -N` lists. |
| `cmake --workflow --preset x86` (or `arm64`, ...) | exactly what one CI job runs |
| `vtest SUITE ...` | iterating on one suite, case selection, `--bless` |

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
- `NAME.clang.symbols`: clang's symbols where `NAME.symbols` (the old
  analysis's object) are not the same; `sema2-run` is held to these.
- arm64 differences: `NAME.aarch64.expect`, `.aarch64.symbols`, `skip-aarch64.tsv`.
- `diag`: `NAME.stderr` snapshots (text, JSON, SARIF).
- shape suites (`asm-shape`, `vir-shape`, `vir-vectorize`): `CHECK`-style lines
  inside the source.
- clang-derived facts (`cxx-sema`, `x86-intrinsics`, `vas-obj`, ...): TSVs,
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
//% xfail bug=TODO-ITEM when=opt:0
#include <stdio.h>
int main(void) { printf("%d\n", WIDTH); return 0; }
```

The `//%` directives ([src/bin/vtest/directive.h](../src/bin/vtest/directive.h),
[SEP-3.md](SEP-3.md)) are `test` (compile, run or syntax), `tags`,
`parametrize` (one row per indented `//%` line), `requires` (`os`, `arch`,
`abi`, `opt`), `units` (more sources of one program), `flags` and `xfail`.
An unknown key or a malformed row is an error with its line.  Older files use
one-line forms that still work: `vcc-flags:`, `vcc-args:`, `vcc-stdin:`,
`vcc-timeout:`, `vcc-requires:`, `vcc-xfail:` and `cxx-run-flags:`,
`cxx-run-units:`, `cxx-run-requires:`, `cxx-run-xfail:`.

Then run it and write its expectation:

```sh
build/linux/src/vtest src/test/vcc/my-test.c --bless
```

Rules:

- **An xfail names a bug.**  It points at its `TODO.md` item; when the bug is
  fixed the case XPASSes, which is an error, so the fix removes the marker in
  the same commit.  No lists of known failures.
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

- **arm64 Linux:** the same suites; natively on an arm64 host, or on x86-64
  with `VTEST_QEMU=1` (needs `qemu-aarch64` and an aarch64 sysroot).
- **Windows MSVC target:** `vtest cxx-run --msvc-root DIR` under Wine, or
  `ctest --preset vcc -L windows` when configuring found msvc-wine
  ([PLAN-msvc.md](PLAN-msvc.md)).
- **Sanitizers:** `cmake --build --preset vcc-asan` (or `vcc-tsan`), then the
  same vtest from `build/linux/src-asan/`.
- **Real projects:** `ctest --test-dir build/cmake/vcc -L packages` builds
  SQLite, Stockfish, OpenTTD and V8 through vcpkg
  ([HOWTO-project-bringup.md](HOWTO-project-bringup.md)).

## Suites by area

`vtest --help` is the full list.  The main ones:

| Area | Suites |
| --- | --- |
| C programs | `vcc` (ours), `gcc`, `gcc-dg`, `gcc-execute`, `tcc`, `inline`, `alias`, `bitint`, `atomic`, `volatile`, `stress` |
| C++ | `cxx-run`, `cxx-sema`, `sema2`, `sema2-growth`, `cxx-spec`, `cxx-abi`, `cxx-mangle`, `cxx-mangle-unit`, `cxx-depfile`, `cxx-prefix`, `cxx-include-guard`, `cxx-debug-lines`, `cxx-apple` |
| ABI and exceptions | `abi`, `cxx-abi`, `eh`, `eh-lsda`, `bflayout`, `ldconst` |
| VIR and optimization | `vir`, `vir-shape`, `vir-vectorize`, `vir-equiv`, `vir-equiv-a64`, `vir-roundtrip`, `vir-run-check`, `vir-mutate`, `vir-slots`, `asm-shape`, `asm-random`, `opt-debug` |
| x86-64 | `x86-intrinsics`, `x86-intrinsics-cxx`, `x86features`, `x86target`, `x86-leaf-frame`, `vir-x86`, `interrupt`, `host-dispatch` |
| Assembler and linker | `vas-obj`, `vlink-dyn`, `vlink-opts`, `vlink-bad`, `vlink-pe-bad`, `vlink-msvc-cmdline`, `pic` |
| Debug info | `dwarf`, `cfi`, `debug-info`, `debug-values`, `debug-coverage` |
| Diagnostics and driver | `diag`, `explain`, `onboarding`, `contracts`, `builtin-consistency` |
| vtest itself | `vtest-self` (src/test/vtest) |

Background, history and the port from Python: [PLAN-tests.md](PLAN-tests.md).
