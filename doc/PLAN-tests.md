# PLAN-tests: every test through CMake, none in Python

Status: proposal (2026-12-13).  One PR, many small commits (one step or one
harness family each); each commit leaves CI green.

## Goal

Run the whole validation quickly, with the least overhead, from one place:
`ctest --preset JOB` (src/CMakePresets.json).  No Python in the test path: the
harnesses in `src/scripts/` are temporary hacks that spawn a process per compile,
link, run and oracle query, each with its own scheduler.  They go away; what
they check stays.

## Where things stand (origin/main, 2026-12-13)

- CTest exists: `src/ci-tests.cmake` has 171 `ci_test(JOB NAME guard CMD)`
  entries labelled by job; `.github/ci/premerge.sh` is gone.  161 of the 171 commands
  are `python3 src/scripts/X.py`.
- `src/scripts/` holds 292 scripts.  Two registries exist: `src/tests.cmake` (3 `vcc_test` entries and an x86 list, the developer entry point) and `src/ci-tests.cmake` (171 `ci_test` entries); T1 makes it one.
- `vtest` (`src/bin/vtest/vtest.cpp`) compiles with `driver::job_run` on the
  shared pool, links with `ld::ld_main`, and runs the image mapped and
  relocated in its own process (no exec, no ld.so): two processes for
  thousands of tests.  `src/scripts/vtestlib.py` is its Python client; four
  harnesses use it (`vcc-x86`, `vcc-torture-execute`, `vcc-gcc-dg`,
  `test-runtime-oracle`).
- Many harnesses compare against clang at test time (`cxx-run`, `vcc-x86`, `cxx-sema`, `vcc-diff`, ...); that is what T3 removes.
- What vtest lacks (TODO.md T-vtest-more): arm64 and macOS hosts, several programs
  per test, run arguments and stdin, libc++ and `-pthread`, expectation files,
  per-case results, parallel run (`vtest run` is one test at a time).

## Design

Principle: a process is spent only on what must be one.

1. **One binary, one process per suite.**  `vtest suite NAME` reads the
   suite's manifest, builds, runs and judges every case itself, on the
   `vtask` pool (`port/task.h`: one CPU budget, so CTest's `-j` and the
   suite's threads do not oversubscribe).  CTest has one entry per suite
   (`cxx-run`, `vcc`, `abi`, ...), not per case; per-case results go to
   `OUT/NAME.junit.xml` and `vtest suite NAME --filter PAT` runs a subset.
2. **Compile and link in process** (exists).  Objects are compared in
   memory (byte compare, ELF symbol table read by `obj/`), never through
   `nm`.
3. **Native only.**  A suite runs on the host's own CPU and OS: x86-64
   Linux today (exists, made parallel: a forked child per batch of images,
   fork without exec, so a crash, hang or `exit` in a test stays contained
   and results come back over a pipe), arm64 Linux and macOS by the same
   loader with that target's relocations.  Other platform/CPU pairs are other
   CI jobs on runners of their own (arm64, x86, musl, macos, msvc), each
   running `ctest --preset JOB`; a case that needs another CPU is dropped
   at collection there (item 5), not skipped and not emulated.  qemu is an edge case: only a developer
   asking for it (`VTEST_QEMU=aarch64`), through `posix_spawn`, no part of CI.
4. **Tests do not run clang and do not depend on it.**  Clang is a
   temporary oracle that taught us what to expect; a test states its
   expectation itself.  Three forms, in order of preference:
   - self-checking programs (exit status 0, `abort()` on failure; the gcc
     torture, c-testsuite and `src/test/cxx/run` tests that already are);
   - expectation files next to the test (`NAME.expect`: stdout, exit status;
     `NAME.symbols`: the symbols an -O0 object defines; `NAME.stderr`:
     diagnostics), checked in, one format shared by all suites;
   - a recorded list per suite for the external corpora (pass lists, known
     failures, `xfail` with its TODO.md item), as `clang-failures.txt` is
     today.
   Expectations are made once by `vtest bless`, a developer command that may
   use whatever produced them first (clang, a hand-checked run of vcc); it is
   not part of `ctest`, and a missing expectation is a collection error, not
   a reason to run a reference compiler.  Blessing is reviewed as a diff.
   `PATH` has no clang for the ctest presets.
5. **Collection is separate from execution, as in pytest.**  `vtest
   collect` walks `src/test/` once and produces the list of cases (id,
   suite, sources, flags, requirements, markers); `vtest run` executes a list.
   A case carries what it needs (`target=aarch64`, `os=linux`, `tool=gdb`,
   `needs=work/testsuites/llvm`, `libcxx`, `wine`) and the host answers once
   at collection (CPU, OS, tools found, directories present).  A case the
   host cannot run is not in the list at all: no compile, no process, no exit-77 skip.  `vtest collect --why` prints what was
   dropped and for which requirement, so a silently empty suite is visible,
   and `--require` (CI) fails when a suite collects fewer cases than its
   recorded floor.  The collected list is cached (keyed by directory
   mtimes) and is the one place directives (`cxx-run-flags:`,
   `diag-vxx-flags:`, `xfail`, `vcc-timeout`, ...) are parsed, by one C++
   parser shared by all suites.  Selection (`--filter`, `-k`, labels,
   `--last-failed`) works on the list, before anything runs.
6. **Pure checks** (`type-names`, `std-headers`, `cxx-spec-refs`,
   `cxx-nullptr`, `cxx-layering`, generated-file `--check`s) become
   `vtest check NAME`: files read once through mmap, one process for all.
7. **Sanitizer and level variants** are presets, not copies: the same
   suite with `VCC_BIN`, `-O` list and `VCC_TIMEOUT_SCALE` from the preset.
8. Typed C++ in `src/bin/vtest/` split by topic (`manifest.cpp`,
   `oracle.cpp`, `runner.cpp`, `suites/NAME.cpp`); plain loops, no lambda
   helpers.

## Steps

| step | what | done when |
|---|---|---|
| T0 | baselines: wall time, CPU time and process count (`strace -f -c`, `perf stat`) of `cxx-run`, `vcc-ctests` (-O0..3), `abi`, `vir-*`, `diag`, the whole `ctest --preset generic` and `arm64` | table in this file; every later step reports against it |
| T1 | `vtest collect` / `vtest run`: requirement markers, host probe, case list and its cache, `--why`, `--require` floors, pool scheduler, JUnit, `--filter`, CTest `add_test` helper replacing `ci_test`'s `sh -c` | `vcc` suite (src/test/vcc) judged by vtest = `vcc-ctests.py --suite vcc` case for case |
| T2 | parallel in-process run (forked batches, crash containment), stdin and arguments | same results, faster than serial at `-j 8` |
| T3 | expectation files and `vtest bless` (one format: `.expect`, `.symbols`, `.stderr`), existing clang-derived results converted once, per-suite known-failure lists | the converted suites run with clang absent from `PATH` and give the same verdicts |
| T4 | port `cxx-run` (-O0..3: `.symbols` and `.expect` files in place of clang's, reuse check) | identical pass/fail on src/test/cxx/run at every level; `cxx-run.py`, `cxx-reuse.py` deleted |
| T5 | the C suites natively: `vcc-x86.py` (gcc torture, tcc tests2, vcc, inline: expectations from T3 instead of clang's native build) becomes `vtest suite`; `vcc-ctests.py` is arm64 bare metal under qemu-system (its runtime `src/test/rt`, semihosting) and is not ported: the arm64 job gets the same suites natively in T6 | `vcc-x86.py`, `vcc-torture-execute.py`, `vcc-gcc-dg.py` deleted; `vcc-ctests.py` leaves the arm64 job when T6 lands |
| T6 | native arm64 (Linux, macOS): loader for R_AARCH64; `abi` (two compilers per test), `eh`, `atomic`, `bitint`; the qemu path only as the opt-in edge case | arm64 and macos jobs run with no Python |
| T7 | pure checks and VIR/sema families (`vir-*`, `cxx-sema`, `diag`, `field-uses`, `vref`, ...) | `ci_test` has no `python3` command |
| T8 | delete `src/scripts/vtestlib.py`, `hostenv.py` (and its successors `llvmtools.py`, `paths.py`, `cmakebuild.py`) and dead scripts; AGENTS.md's command list becomes `ctest -L` / `vtest suite`; presets for sanitizers | `src/scripts/` holds only what is not a test (fetch, generators, project builds) |

Out of scope: the project harnesses (`pg`, `v8`, `skia`, `stockfish`,
kernel), which need `work/` and are not CI tests; the generators in
`src/tools/gen-*.py` (a later plan).

## Rules for every commit

- A ported harness is deleted in the commit that makes its replacement pass
  the same cases; its `ci_test` line and AGENTS.md entry go with it.
- A case that passes under the Python harness fails under vtest (or the
  reverse) is a bug in one of them: find which, do not bless it away.
- Report wall time, CPU time and process count against T0 in the commit
  message.
- Known failures (`xfail`) and their TODO.md items carry over unchanged.

## T0 baselines (x86-64 Linux, 16 cores, `-j 8`, 2026-12-13)

| harness | cold | warm | notes |
|---|---|---|---|
| `vcc-x86.py --suite vcc` (537 tests, 525 pass, 12 skipped) | 41.5 s: clang references 38.3, `vtest build` 3.1, compare 0.1 | 2.6 s wall, 4.8 s user, 1.1 s sys | 93 % of a cold run is clang; the in-process vcc side is 3 s |

Still to measure: `cxx-run` (-O0..3), the other `ctest --preset generic`
and `x86` entries.  This machine has no `strace` or `perf`, so process counts
come from `vtest`'s own counters (T1 adds them).

## Status (2026-12-13)

- T0: partly measured (above).
- T1: done.  `vtest collect|suite` (`src/bin/vtest/suite.cpp`, `collect.cpp`, `host.cpp`,
  `expect.cpp`; a suite is one self-registering `suite-NAME.cpp`).  The `vcc` suite: 530
  tests pass at -O0..3 in 3 s each (7 arm64-only tests dropped at collection), no clang.
- T2: shards (`vtest run --shard K/N`, one process each) and a crash staying in its shard
  are done; stdin and arguments are not.
- T3: `.expect` files and `--bless` done for `vcc` (231 files, equal to clang's recorded
  output for all 526 tests that had a reference).  `.symbols` and `.stderr`: with T4 / T7.
- T4: done on x86-64.  `vtest suite cxx-run` (`suite-cxx-run.cpp`): 2881 programs of src/test/cxx/run at
  -O0..3 in 4 to 5 s a level (cxx-run.py: arm64 under qemu, clang's references, minutes cold).  Expectations:
  `NAME.expect` (578 files; vcc's run blessed, then every one compared with clang x86-64's own run: only
  explained differences, below) and `NAME.symbols` (-O0; `suite-symbols.cpp` reads the object's symbol table
  in-process).  Needed in vtest: `atexit`/`__cxa_atexit` run at the test's exit (static destructors),
  `--vtest-native`/`--vtest-link` (programs with `-fexceptions` link libstdc++ and go through the system
  loader, vlink `--eh-frame-hdr`), `src/test/rt/cxx-native.c` (`operator new`, guards, pure virtual).  Tests that
  asserted AArch64 or aborted on both compilers were corrected (lambdas, lambda-capture-*, array-member-special-members,
  clang-unary-type-traits).  Not ported: `cxx-reuse.py`'s alone-against-batch byte comparison (the ctest entries set
  `VCC_VMREG_CHECK=1`, so regions handed back are poisoned in the one-process compile); arm64 coverage of
  cxx-run until T6 (the arm64 job loses it).  Found: TODO.md "C++ on x86-64".
- T5: in progress on branch `tests/t5-c-suites`.
- T7 VIR and records, in progress on branch `tests/t7-vir`: check suites (`Suite::run`, `src/bin/vtest/check.cpp`:
  name filter, pool or a forked child per case, report; `regex.cpp`: the small regular expression the CHECK lines
  use) and `vtest suite vir` (src/test/vir, 511 cases, 0.8 s; virtest's body runs forked in process as
  `virtest::run`; the 56 generated exposure cases are now checked-in files under `vir/exposure` and
  `vir/bad/M1-exposure-*`), `vir-shape` (39, 0.03 s), `vir-vectorize` (4 cases = 12 checks), `vir-mutate`
  (`VTEST_MUTANTS`, 3000 mutants in 0.14 s).  `vir-test.py`, `vir-exposure.py`, `vir-shape.py` and
  `vir-vectorize.py` are deleted (Python: 1.3 s, 0.1 s, 0.04 s); the 14 `vir/compile-fail` cases are CTest entries
  running the host C++ compiler.  `asm-shape` (78 files = the 201 checks, 0.03 s; Python 0.9 s; regex.cpp grew
  lazy quantifiers, lookahead, back references, `\b`, `{m,n}`) and `vir-roundtrip`, `vir-roundtrip-x86` (2385 TUs each, units read
  back and `--equiv compact,redundant-extensions` run in process, 13.5 s; Python 15.8 s, arm64 only: 20946 functions, 0
  failed on both).  The 13 host-program harnesses (`vcc-switch-plan`, `udivconst`, `sdivconst`, `rec-*`, `flow*`,
  `unused-init`, `emit-names`: Python that wrote a C++ program, compiled it with clang against an implementation file of
  `src/` and ran it) are `src/test/codegen-units/*.cpp` built by CMake (`unit-tests.cmake`, label `unit`, fixture
  `unit-tests`) and run by CTest, 16 tests in 0.1 s; the multiply-recipe mutation is a CTest script (`unit-mutant.cmake`);
  `vcc-rec-slots.py`'s two mutations named code that no longer exists and CI never ran them (dropped).
  `tail-controls` (`suite-tail-controls.cpp`, 4 cases: both targets, VCC_DR=0 and 1, twelve compiles in one process each;
  0.01 s against 0.08 s; moved from the arm64 job to generic, where vtest is built).  Left: virgen (a Python
  generator), slot-observable, opt-rules, constant-control, switch-bitsets (they read assembly of two targets and run
  it under qemu, and share the 1000-line opt-rules.py).
- T7: the families below; 128 distinct scripts (1 MB of Python) stand behind the 171
  `ci_test` entries of `src/ci-tests.cmake`.
  Source checks: done for std-headers, type-names, cxx-nullptr, cxx-layering,
  cxx-spec-anchors, host-portability (`vtest check NAME`, `src/bin/vtest/check*.cpp`; the tree is read
  once, hand-written scanners, no regex; `vtest check all`, `vtest check NAME --selftest` over
  `src/test/check/NAME/{tree,expected.txt}`; each was diffed against its Python on the tree and on
  seeded fixtures, then the Python deleted) and process-test (a ctest entry of the `process-test`
  target).  Wall time, Python to vtest: std-headers 0.39 to 0.03 s, type-names 0.60 to 0.08 s,
  cxx-nullptr 0.91 to 0.02 s, cxx-layering 0.01 to 0.002 s, cxx-spec-anchors 0.13 to 0.007 s,
  host-portability 3.4 to 0.19 s; all six in 0.04 s of one process after the 0.04 s read of the tree.
  Lint drivers: `vtest check lint` (run-clang-tidy, the baseline JSON, --bless/--report; the pre-commit hook
  and CI call it), `vtest check lambda-escape[-cases]` (clang-query on the task pool); `vtest gen builtin-tests
  [--check]` replaces gen-builtin-tests.py; `vtest gen memory-cells` and `vtest gen semantic-views` replace their
  generators (output byte-identical apart from the header comment); `vtest check syntax-audit` (clang-tidy custom
  checks on the pool, the casts rule, the sema baseline, --bless; 0.09 s for the casts against 0.34 s, 28 s for
  the views at -j 4 as the Python) and `vtest check syntax-conformance` (3905 files, popen of v++ per file, 1.1 s
  against 0.8 s) replace theirs.  Then `vtest check spec-refs` (all modes, `spec-grammar.cpp` shared; 0.21 s
  against 0.43 s; one difference on the real tree: `postfix-expression` is defined in two subclauses and the
  Python's glob order picked one arbitrarily, vtest sorts), `vtest gen parse-examples` (416 files byte-identical),
  `vtest gen spec-examples` (the render half, 590 files byte-identical, 0.16 s against 0.55 s: the clang++-23
  chooser stays `src/tools/gen-spec-examples.py`, its answers are the checked-in manifest.tsv) and `vtest gen
  syntax-views` (20308 lines identical apart from the header, `--check` 0.08 s against 0.19 s; the parser's
  choices are `gen-syntax-views-data.inc`).  cxx-spec-conformance's checker was already `vtest suite cxx-spec`.
  The work/spec tests are registered in tests.cmake only when work/spec exists at configure time.  Left:
  `vtest gen diagids` regenerates `src/diag/diagnostic-ids.inc` in C++ (2026-12-14; it replaces
  `src/tools/gen-diagids.py` and `src/scripts/vcc-diagcov.py`): the format literals of the diagnostic calls of today's sources
  (a call table from the declarations' `VFORMAT(n, m)`: `report_error`, `report_warning`, `codegen_fatal_report`,
  `diag_record_begin`, `PP_ERROR`, ...: 26 calls; the old table still named `cc_report_*`, which is why it found 132
  formats of 572), the ids set at call sites (`->id = "..."`), and `src/diag/clang-diagnostic-names.tsv` (name, class, -W
  group and template of the C-bucket diagnostics and of the table's ids; recorded by `vtest snapshot diagids` =
  `src/scripts/clangdiag.py names`, the only place the .td files are read).  A format already in the table keeps its id (the
  match of a vcc format to a clang diagnostic is a judgement the earlier matcher made once; the table is its record); a
  new format gets the clang diagnostic whose template reads the same and whose class the call can report, else `vcc_` and
  its words.  Regenerating changed the table by 37 formats added (two clang names, 35 `vcc_*`), 32 rows dropped that no
  source passes any more, and the header line; `--check` also holds that regenerating gives the file.
  `src/scripts/clangdiag.py` stays as the snapshot driver (`src/tools/gen-cplusplus-data.py` reads it too).

- T7 diagnostics and objects: in progress on branch `tests/t7-diag`.  `vtest suite diag`
  (`snapshot.cpp`: the engine of snapshot suites, a case is probes run in process through `driver::job_run`
  on the pool with the job's own environment and descriptors; `suite-diag.cpp`) replaces `vcc-diag.py`: 373 cases
  in 0.03 s (the Python: 1.2 s wall).  Kept: the `.stderr`, `.json`, `.sarif`, `.narrated` and `.fixed` files, an id on
  every C diagnostic, exit status non-zero exactly when an error is reported, `--fix` settling.  Dropped with the
  clang runs: the location comparison (the snapshot holds the locations), the JSON-rebuilds-the-text and SARIF
  validity checks (`src/scripts/diag-render.py` and `sarif-check.py` stay: `vcc-mutate.py` uses them).  The `.sarif`
  and `.json` files are v++'s raw output, no longer re-indented.  Found: `cxx_narrowing_unary_bit_field` now
  accepts what clang rejects (xfail, TODO.md); two snapshots held stale source line numbers.
  `vtest suite field-uses` replaces `vcc-field-uses.py` (11 cases + the refusals and the mode off as cases: 0.00 s, the
  Python 2.2 s); the job checks the environment it is given (`driver::environment_get`) and the selection file's errors go
  to the job's errfd (they went to stderr); `rename-table.py --selftest` is its own `ci_test` line.
  `vtest suite cxx-include-guard` (16 cases) and `cxx-depfile` (3 modes, run from a copy in another directory) replace
  their scripts: clang++'s answers (tokens and diagnostics `main.expect`, depfiles `expect-MODE.d`) were checked in after
  a run of the old comparison, 0.01 s each.  Probes can run in a copy of a directory (LINKS) and compare an output file.
  `vtest suite vas-obj` (114 objects: `NAME.s.object` = SHA-256 and size of clang's object, or `failed` and the error lines clang
  reported) replaces the plain half of `vas-obj.py` in 0.04 s (Python 3 s with 226 clang runs); the `-g` half too (217 cases, 0.11 s): the driver
  has `-fdebug-compilation-dir=` and cc1as's `-dwarf-debug-producer`, and the assembler's directory 0 is the job's compilation directory,
  not the process's cwd; `vas-obj.py` is deleted.  Found by running the assembler in one process: `as_begin` left `.intel_syntax`, the x86 prefix state and the
  register-alias table (a dangling pointer into the truncated definitions region) from the previous source: fixed.
  `vtest suite pic` replaces `vcc-pic.py` (12 cases, 184 compiles: 0.03 s, Python 5 s): GOT/TLS relocations and symbols read from the
  object in process (`snapshot-elf.cpp`), expectations from clang's objects (`pic/*.expect`, `const-reloc.sections`); the variants
  that assembled vcc's `-S` output with clang are dropped (clang is not run).
  `vtest suite bflayout` replaces `vcc-bflayout.py`: three generated record files (300 records each) and the claims of
  `--vcc-layout-checks` for six targets, clang-verified when made (0 rejected), checked in; 0.01 s.  The random generator is gone
  (a new seed was a new clang check each run).
  `vtest suite ldconst` replaces `vcc-ldconst.py`: 800 generated literals and 800 folds, the bytes of the arrays for aarch64 and x86-64
  Linux (clang's, identical to vcc's when checked in: 1600/1600 each), 0.08 s.  The Windows `-S` text variant is dropped.
  `vtest suite c2y-cache` replaces `vcc-c2y-cache.py`: the same mixed c23/c2y job sequences as `v++ --batch` ran, now jobs of one vtest
  process (8 cases of 12 jobs), diagnostic lines checked in; run plain and with `VCC_DR=1 VCC_DR_GAIN=0` (ctest `c2y-cache-replay`).
  `vtest suite embed-search` replaces `vcc-embed-search.py`: the tree is checked in (`src/test/embed-search`), clang's tokens and `-M` lists
  for both targets are `sub/NAME.expect` (made from clang when the old comparison passed), the two rejects must say `file not found`;
  the case with an absolute path into a temp directory is dropped.  0.01 s (Python 0.6 s).
  `vtest suite cxx-debug-lines` replaces `cxx-debug-lines.py`: 6 cases in 0.04 s, without clang++ (its rows for the marked lines were only a check
  of the test programs, made when they were written).
  `vtest suite debug-coverage` replaces the unit-test half of `debug-coverage.py` (10 floors in 0.02 s); the `suites` measurement against clang stays
  as `src/scripts/debug-coverage.py`, a report and not a test.
  `vtest suite debug-values` replaces `debug-values.py`: v++ -g object linked in process (vlink, glibc runtime), gdb run through popen, values compared
  with the program's `.expect` (clang's values, made once with gdb; the lldb path is gone), 15 cases in 0.5 s.  The suite is absent without gdb.
  `vtest suite debug-info` replaces `debug-info.py`: the renderer of the DIEs is C++ now (llvm-dwarfdump through popen), clang's renderings are
  checked in (`src/test/debug-info/*.expect`, made once by the Python), 18 cases in 0.09 s.  `ProbeFormat::Rendered`/`Probe::render`.
  `vtest suite dwarf` replaces `vcc-dwarf.py`: 3800 checks (aarch64 and x86-64 Linux; the Python's CI line was aarch64 only) in 8 s against
  ~2 min.  clang is no longer the oracle: its rows were only counted, never failed, and `-c` = assembling `-S` runs through our own assembler
  in process (vas-obj has its objects equal clang's).  The MinGW and `--gflag` variants of the Python are not ported (Windows is paused).
  `vtest suite onboarding` replaces `vcc-onboarding.py` and `test-onboarding.py`: the `.test` files became directories (`broken.c`, `fixed.c`, `valid.c`,
  `stderr.expect`, `narrated.expect`, `case.txt`), 49 cases in 0.02 s.  Dropped with clang: system-header discovery, the broken-example-acceptance comparator,
  the external-linker story (now vcc + vlink + the host runtime, x86-64 only).  The JSON-rebuilds-text and SARIF checks stay `vcc-mutate.py --formats`'s
  (`diag-render.py` and `sarif-check.py` are still imported by it and by `vcc-driver.py`).
  `vtest suite vlink-opts` replaces `vlink-opts.py`: 79 cases (inputs made once, ld.lld's answers checked in: image SHA-256 and program headers, stderr of
  the undefined-symbol cases, `--print-gc-sections`, `-r` lazy members and groups), 0.08 s.  `ld_main` takes an `out` FILE (`--version`, `--print-gc-sections`);
  `--version` alone returns 0 instead of `exit(0)`.  The `-r` outputs are linked by vlink, no longer by lld.
  `vtest suite cfi` replaces `vcc-cfi.py`: 1722 files checked, 516 dropped (`Probe::skip_if_fails`: they do not compile alone with the
  flags), 5 s against 16 s; llvm-dwarfdump and llvm-nm are found at collection (`tool_path`), the suite is absent without them; the
  new `Probe::verify` hook holds the check.
  `vtest suite vlink-bad` replaces `vlink-bad.py` (the 42 corrupt inputs are checked in, made once; vlink, vobjcopy -O binary and vnm run
  through `ld::ld_main`, `objcopy_main`, `nm_main` in process; 0.01 s against 2 s; the asan job runs it).  Found: vobjcopy and vnm keep
  state in globals, so the engine runs them one at a time.
  `vtest suite vlink-pe-bad` replaces `vlink-pe-bad.py` (good object, two archives and an import record checked in, 533 corruptions written at
  collection, 300 of them random bytes of a fixed xorshift seed, not Python's; 0.08 s against ~1 min; `check_links_or_errors`).
  `vtest suite cxx-prefix` replaces `cxx-prefix.py` (x86-64 objects now, the Python compiled for arm64): `-fcxx-prefix=P` against `-include P`
  over src/test/cxx/run and src/test/cxx/prefix, 2885 pairs in 3 s (Python 5 s).  Finding: the two modes number local labels differently
  (`.LCPI88_0` is the function's symbol index, `.L.str.91` counts the strings before it; both depend on the declarations before the
  function); the check compares the objects with those numbers left out (`elf_canonical_text`).

- T7 run-time behaviour (branch `tests/t7-runtime`, in progress): `vtest suite bitint` (`suite-bitint.cpp`; 76 programs run
  natively: 10 wide-arithmetic widths, 30 float conversions, constants, 6 `_ExtInt` widths, 7 C90/C99 modes, 12 calling-convention
  shapes) and `vtest suite contracts` (`suite-contracts.cpp`; per target: constexpr/vector/switch rejections, snapshot and
  declaration-cache replay, `_ExtInt` warnings, C90 digraph paste, stdin, mixed-mode batch) replace `vcc-bitint.py`,
  `vcc-bitint-abi.py`, `vcc-bitint-constants.py`, `vcc-bitint-float.py`, `vcc-bitint-replay.py`, `vcc-extint.py` and
  `vcc-c90.py` (Python: 1.7 + 1.9 + 0.4 + 25.9 + 0.2 + 1.0 + 1.0 s, 32 s; vtest: bitint 0.2 s, contracts 0.1 s).  The
  expected values were written once by the scripts' independent integer oracle and are checked in (`src/test/bitint/generated`,
  3 MB, mostly the 7001-bit float callers); the second compiler of the cross-compiler ABI cases is gone (vcc caller and vcc
  callee only), so the clang-side half of those cases is not run.  Verdicts equal the Python's: every case passes except
  `abi/500-*-align32` (the Python's two vcc/vcc failures, 32-aligned `_BitInt(500)` stack argument, xfail with its TODO.md item).
  `common-test.py` is the CMake tests `unit-common-*` (src/unit-tests.cmake, label unit; 11 tests, 0.76 s against the Python's 2.7 s, same verdicts, ASan+UBSan on).
  Not ported yet: abi, eh, atomic (needs libatomic in the link), stress, vccd-test, vsh-test, common-test, test-runtime-*.
- T7 C++ front end, in progress on branch `tests/t7-cxxfe`: `vtest suite cxx-spec` (`suite-cxx-spec.cpp`) replaces
  `cxx-spec-conformance.py`: 590 examples, the verdict lines of src/test/cxx/spec/n4861/results.tsv as the expectation
  (`--bless` rewrites it, byte-identical to the Python's bless), each example in a forked child with in-process compiles;
  5.1 s (Python 5.4 s: the compiles dominate, 33 s of CPU either way, but 0 v++ processes).  Needs work/spec rendered
  and libc++ headers (`LIBCXX_INC`); without them it fails, it does not skip.
  `vtest suite cxx-unsupported` (17 cases, `ProbeFormat::Refusal`: status 1 and the text with vcc's source line numbers as N;
  0.01 s, Python 0.07 s) replaces `cxx-unsupported.py`.
  `vtest suite cxx-mangle-unit` (32 files, 183 symbols read from the object's symbol table in process; 0.01 s, Python 0.09 s)
  replaces `cxx-mangle-unit.py`; its `--clang` half (are the in-file expectations clang's) is gone from the test path:
  the expectations were checked against clang++ when written.
  `vtest suite cxx-target` (`suite-cxx-target.cpp`, 15 cases: msvc selectany COMDATs, pointer-cast diagnostics, the C and C++ Windows
  data models, the 11 `layout-ms` fixtures; the LLP64 macro values are written in the suite instead of read from clang; 0.02 s,
  the four Pythons 0.46 s) replaces `cxx-msvc-comdat.py`, `vcc-msvc-model.py`, `cxx-win64-model.py`, `cxx-layout-ms.py`.
  `vtest suite cxx-apple` (5 files at -O0 and -O2, `-fvir-report`'s lines read from the child's captured stderr; 0.01 s, Python 0.08 s)
  replaces `cxx-apple.py`.
  `vtest suite builtins` (6 stub diagnostics + 3 `builtin_body_*.c` at both targets and -O0..-O3: 9 cases, 0.04 s; Python 0.27 s) replaces
  `vcc-builtin-bodies.py` and `vcc-builtins.py --check-stubs`.
  `vtest suite vref-bindings` (`ProbeFormat::Stdout`; 0.00 s) and `cxx-libcxx-apps` (15 programs, -O0..-O3 for five, only a crash fails; 0.45 s,
  Python 0.35 s: the compiles dominate) replace `vref-bindings.py` and `cxx-libcxx-apps.py`.
  `vtest suite cxx-mangle` (15 clang CodeGenCXX mangling tests, clang's `_Z` symbols converted once into src/test/cxx/mangle-clang/NAME.expect;
  0.01 s) is the CI test; `cxx-mangle.py` (finds more passing files) and `cxx-mangle-same.py` (build against build identity gate over 2845
  inputs, imports cxx-mangle.py) stay as developer tools, in no CI job.
  `cxx-target` also has the 20 `mangle-ms` fixtures (the Microsoft symbol dump against the `// MSVC:` lines, which cl checked; clang's COFF
  object cross-check is gone) and the table-coverage case: replaces `cxx-mangle-ms.py`.
  `layout-ms-random/seed1,2.cpp` (the old generator's two CI seeds, 900 random records each, clang's sizes and offsets baked in as static_asserts,
  200 KB each) replace `cxx-layout-ms-random.py`.
  `vtest suite builtins -k arity/` (src/test/builtins/invalid-arity.c, the output of `vtest gen builtin-tests --invalid-arity` checked in; ctest
  `builtin-integer-arity-current` keeps it equal to the registry's) replaces `vcc-builtins.py --check-integer-arity`; its clang run is gone.
  `vtest suite builtins -k sample/` (the 16 typed sample calls at -O0..-O3: no crash; v++'s `--sample-calls` half, clang's compile of the same
  samples and its table-membership check are gone from the test path; the python ledger modes stay as developer tools) replaces `builtin-typed-samples`.
  `vtest suite builtin-consistency` (suite-builtin-consistency.cpp: the C++ port of the probes, 724 builtins from src/test/builtins/table.tsv,
  written once from the sources; 2 cases (targets), 1.7 s; Python 8.0 s; the same 757 known violations, `--bless` rewrites
  consistency-failures.txt) replaces `vcc-builtins.py --check-consistency`.  `src/scripts/vcc-builtins-consistency.py` stays as the library of the
  developer tool `vcc-builtins-demand.py`.  Follow-up: table.tsv is not checked against the sources (a new builtin is not probed until added).
  Not ported, and why: `cxx-mangle.py`, `cxx-mangle-same.py`, `vref-*`, `vcc-diff/sema/verify/mutate`.
  `vtest suite atomic` (3 hosted programs with threads; libatomic found by the host probe, resolved in vtest's process by dlopen) replaces `vcc-atomic.py` (0.0 s; the arm64 CI line is gone: vtest's native C builds are x86-64 only).
  `vtest suite stress` (`suite-stress.cpp`: the 50 generated pathological inputs by v++, 46 of them also through the shim and a private vccd per case, which must survive and still serve a normal TU) replaces `vcc-stress.py`: 96 cases in 9 s at -j 6 (the Python 13.2 s + 14.8 s); same verdicts, all pass.
  `vtest suite vsh` (`suite-vsh.cpp`; scripts in `src/test/vsh/cases.tsv`, dash's answers checked in as `cases.expect`: status, stdout, stderr, the files left, objects as present; the dash run is done once, a vccd and the declined-recipe count are as before) replaces `vsh-test.py`: 35 cases, 0.3 s (Python 0.4 s, 34 cases: it skipped `cc+fixdep` without a kernel tree; the two cases that need kbuild's fixdep are not ported).
  `vtest suite vccd` (`suite-vccd.cpp`; 24 of `vccd-test.py`'s 37 cases: access, malformed requests, fd counts, 2 MB request, SIGTERM drain, build-id refusal, cache edits, umask, concurrency, memory restart, each against a private vccd; 24 pass in 4.3 s at -j 4, the Python ran its 37 in 21 s) leaves in `vccd-test.py` the 13 cases for the second user, autostart, killed client, win64 shim, scheduling groups, diagnostics and link isolation (ported in T7 rest, below).
  `vtest suite abi` (43 C directories) and `cxx-abi` (21 C++ directories that say `abi-cxx-x86_64`) build caller and callee by vcc and run them natively; `caller.expect` is what clang x clang printed, checked once here against clang/clang++ for all 64 (and the old Python's x86-64 run: 64 pass, 24.6 s; these: 0.1 s).  The mixed clang/vcc combinations are no longer run (they need clang at test time), and `vcc-abi.py` stays for its arm64 (qemu), Apple host and win64 modes and `vcc-abi-generated.py` for the GCC/LLVM generators (they need the fetched suites).
  `vtest suite eh` (in `suite-cxx-run.cpp`: the 6 C tests with their C++ halves and 37 `cxx_*.cpp` programs of src/test/eh, all by vcc with -fexceptions and the system's libstdc++ unwinder, -O0..3 in ctest; 43 pass in 0.1 s a level; the 8 expectation files are what clang++ printed, checked once) replaces the x86-64 part of `vcc-eh.py` (the Python, all four levels: ~10 s).  `vcc-eh.py` stays for the arm64 qemu runs, the `--lsda` structure comparison against clang++'s tables (needs checked-in structure summaries) and the `-fvir-report` markers of 8 files (`eh-prebuilt`, `eh-refused`).
  Not ported yet: the LSDA comparison, the rest of vccd-test.  test-runtime-exceptions/oracle test the Python qemu harness (vcc-ctests.py) and go with it.

- T7 run-time behaviour (branch `tests/t7-runtime`, in progress): `vtest suite bitint` (`suite-bitint.cpp`; 76 programs run
  natively: 10 wide-arithmetic widths, 30 float conversions, constants, 6 `_ExtInt` widths, 7 C90/C99 modes, 12 calling-convention
  shapes) and `vtest suite contracts` (`suite-contracts.cpp`; per target: constexpr/vector/switch rejections, snapshot and
  declaration-cache replay, `_ExtInt` warnings, C90 digraph paste, stdin, mixed-mode batch) replace `vcc-bitint.py`,
  `vcc-bitint-abi.py`, `vcc-bitint-constants.py`, `vcc-bitint-float.py`, `vcc-bitint-replay.py`, `vcc-extint.py` and
  `vcc-c90.py` (Python: 1.7 + 1.9 + 0.4 + 25.9 + 0.2 + 1.0 + 1.0 s, 32 s; vtest: bitint 0.2 s, contracts 0.1 s).  The
  expected values were written once by the scripts' independent integer oracle and are checked in (`src/test/bitint/generated`,
  3 MB, mostly the 7001-bit float callers); the second compiler of the cross-compiler ABI cases is gone (vcc caller and vcc
  callee only), so the clang-side half of those cases is not run.  Verdicts equal the Python's: every case passes except
  `abi/500-*-align32` (the Python's two vcc/vcc failures, 32-aligned `_BitInt(500)` stack argument, xfail with its TODO.md item).
  `common-test.py` is the CMake tests `unit-common-*` (src/unit-tests.cmake, label unit; 11 tests, 0.76 s against the Python's 2.7 s, same verdicts, ASan+UBSan on).
  Not ported yet: abi, eh, atomic (needs libatomic in the link), stress, vccd-test, vsh-test, common-test, test-runtime-*.

### T7 families

| family | scripts | how |
|---|---|---|
| source checks | std-headers, type-names, cxx-nullptr, cxx-layering, cxx-spec-anchors, cxx-spec-refs, host-portability, process-test | `vtest check NAME`: files read once, scanned with the lexer; baselines stay data files |
| lint tools | cxx-lint, cxx-syntax-audit, cxx-lambda-escape | clang-tidy/clang-query drivers: a CMake target running the tool, the baseline compared in C++ (the tools are lints, not tests of vcc) |
| generated-file checks | gen-*.py `--check`, cxx-spec-render, cxx-syntax-views | the generators are Python today; `--check` becomes a C++ regeneration compare or the generators are ported (later plan) |
| VIR and records | vir-test, vir-exposure, vir-roundtrip, vir-shape, vir-vectorize, asm-shape, vcc-switch-plan, udivconst, sdivconst, rec-*, flow*, slot-observable, opt-rules, tail-controls, constant-control, switch-bitsets, virgen | suites over `.vir` / C inputs with `.expect` / CHECK lines, in process (`virtest` library) |
| diagnostics and objects | vcc-diag, field-uses, onboarding, vas-obj, vlink-opts, vlink-bad, vlink-pe-bad, pic, cfi, dwarf, debug-*, cxx-depfile, cxx-prefix, cxx-include-guard, bflayout, ldconst | snapshot suites: `.stderr` / `.s` / `.o` expectations next to the input |
| C++ front end vs clang's tests | cxx-sema (74 K), cxx-spec-conformance, cxx-mangle-*, cxx-unsupported, cxx-libcxx-apps, vcc-builtins | the recorded known-failure lists are the expectation; the clang-derived claims are converted once |
| run-time behaviour | abi, eh, atomic, bitint*, extint, c90, stress, vccd-test, vsh-test, vir-run-check, interrupt | native suites (two compilers per ABI test: the second is a checked-in object or source) |
| kept as tools | fetch-testsuites.sh, pg/, v8/, skia/, stockfish/, gen-*.py, kbuild | not CI tests |
### T5 status (partly done)

`vtest suite gcc|tcc|inline|alias` (`src/bin/vtest/suite-gcc.cpp`, `suite-tcc.cpp`; dg-option parsing and skip tables in `collect.cpp`): 1615 gcc torture, 105 tcc, 84+1 xfail inline, 45 alias tests pass at -O0..3 with `-fvir-verify -fvir-check -fvir-passes=verify`, 2.3 s, 0.5 s, 0.1 s, 0.1 s of wall time (the Python harness: 40 s cold).  Verdicts equal vcc-x86.py's (skip sets recorded from its clang references in each suite's `skip.tsv`; the 9+9+1+9 tests that print were blessed only after vcc's output equalled clang's byte for byte).  `ctest`: `{vcc,gcc,tcc,inline,alias}-verify-O{0..3}`.
Done afterwards: `gcc-dg` and `gcc-execute` (work/testsuites/gcc, dropped when absent; -O0 as the old harnesses ran: gcc-dg 1848 pass / 38 xfail, gcc-execute 120 pass) replace `vcc-gcc-dg.py` and `vcc-torture-execute.py` (deleted, with `test-gcc-dg.py`; the old `--suite errors` row-parity mode compared clang's diagnostics and is dropped: diagnostics belong to the diag suite).  At -O1..3 they find optimizer gaps (the `link_error` tests of builtin-cproj-2, builtin-ctype, fp-cmp-6/-9: a constant not folded; pr94988 aborts at -O2/-O3).  Left: `vcc-x86.py` stays because bitint, abi and runtime harnesses import it as a module and `--objcmp`, `--vlink`, `--fpcheck` have no vtest equivalent yet.

T5 finished: `vcc-x86.py`, `vtestlib.py`, `test-runtime-stdio.py` (its program is now the vcc test `stdio-native`) are deleted.  Per-case stdin, arguments and timeout (`vcc-stdin:`, `vcc-args:`, `vcc-timeout:`, T2) are in vtest; `vtest suite --pie|--pic` replace vcc-x86.py's options.  Modes of vcc-x86.py dropped, with the reason: `--objcmp` (vasm against clang's assembler byte for byte: an oracle comparison that `vas-obj.py` and `vas-corpus.py` already make; the `v++ -c` = object of `v++ -S`'s text half is `vtest suite x86-objects`), `--vlink` (lld as the oracle for the loaded image: `vlink-opts.py`/`vlink-dyn.py` and the ld.lld parity runs cover it), `--fpcheck` (`vcc-fpcheck.py`).  The clang-versus-vcc harnesses (`vcc-abi.py`, `vcc-bitint.py`, `vcc-bitint-abi.py`) take their compile/link/run helpers from `src/scripts/x86host.py`: they are oracle comparisons by design.  Not ported: `test-verify.py` (unit tests of `vcc-verify.py`'s checker function, not a suite), `test-libc-test.py`, `test-kefir.py` (see the report).


## cxx-sema without clang (T7, re-architecture)

Decision (user): the suite does not run clang.  Clang runs only in an occasional developer-only snapshot,
`vtest snapshot cxx-sema` (LLVM=/usr/lib/llvm-23; it runs `src/scripts/cxx-sema-snapshot.py`, the only place clang runs),
which records clang's facts about clang's own C++ tests in `src/test/cxx/sema/`, keyed by test, options and source
location or entity name, never by text v++ generated.  The files' headers hold clang's version and flags (a drift
shows in a diff); a second run changes nothing.  `vtest suite cxx-sema` (needs `work/testsuites/llvm`; 4930 runs,
~6 s) runs v++ in process, one forked child per run, and compares.  `--bless` rewrites the failure lines of its kinds
in `clang-failures.txt` and all of `clang-accepted.txt`.

| check | clang's fact (recorded) | file | status |
|---|---|---|---|
| verdicts | error, syntax-error, fatal and crash lines per run | `clang-oracle.tsv` 0.5 MB | suite; same results as the old `cxx-sema.py --check` (0 differences) |
| layout | `-fdump-record-layouts` records per run | `clang-layouts.tsv` 4.8 MB | suite; the same 12 known layout failures |
| symbols | symbols `clang -O0`'s object defines | `clang-symbols.tsv` 0.3 MB | suite; same 2 known failures |
| lookup | `-ast-dump=json`: declaration chain of each name use at ROW:COL | `clang-references.tsv` 3.1 MB | suite; the known lookup failures |
| declaration claims | libclang's canonical type of the declaration named at ROW:COL (v++'s claim names only the place) | `clang-types-*.tsv` | suite (`claims`); 29 known failures recorded (below); the old tool had 6, only 6 of the lines coincide |
| type claims, value category, constants | libclang's canonical type of each expression at BEGIN-END, its category (`-ast-dump=json`), the value `clang_Cursor_Evaluate` gives | `clang-types-*.tsv` | suite (`types`); 112 known failures recorded; the old tool had 32 and the sets differ (below) |
| lowering | the symbols `clang -O0`'s object defines, against those of `v++ -c -O0`'s, read in process | `clang-symbols.tsv` | suite (`lower`); the same 19 known failures as the old tool; `.symbols` of `cxx-run` is no cover (it is cxx-run's own programs) |

Recorded data: `clang-types-CXX.tsv` 1.1 MB, `-SemaCXX.tsv` 4.2 MB, `-SemaTemplate.tsv` 0.15 MB, `-src.tsv` 0.28 MB
(split by suite directory, under 5 MB each; a second snapshot run changes nothing).  v++'s side
(`-fcxx-dump=declaration-claims,type-claims`) now gives each claim its place (`LINE:COLUMN` of the name, `BL:BC-EL:EC` of the
expression).  The snapshot asks v++ for the places only, so no text of v++'s goes to clang.

Normalisation (header of `src/bin/vtest/sema-claims.cpp`): v++'s claim is parsed and printed the way clang prints a
canonical type (declarators inside out, clang's names for the fundamental types, `nullptr_t`, `__va_list`); spaces not between
identifier characters are squashed and the strings are compared.  The value category is the claim's outermost reference.  Constants compare as numbers
(decimal for integers, strtod for floats).  Not compared, because the recorded side cannot be trusted or does not exist: claims on a line
with a clang error; a type that depends on a template parameter, `auto`, `decltype`, a lambda or an unnamed type; a category the JSON
has no node for (`?`); a constant libclang cannot evaluate (`?`: consteval, type traits, some templates, often standard-mode
dependent); unknown-bound arrays compare the declarator without the bound.  A claim at a place the snapshot has no record for is
`unrecorded` (never blessed: run the snapshot).  Where libclang or the JSON gives a wrong fact (type traits it folds to 0,
string literals that initialise an array, implicit `this`, rewritten operators) the mismatch is a known failure in
`clang-failures.txt`, not a looser comparison.

The failure sets of `claims` and `types` are not those of the old tool: it asked clang `__is_same(decltype(e), CLAIM)`, which sees
sugar and context differently from a canonical type read from the AST (extern arrays completed later, `const` on an array
element, string literals, implicit `this`, libclang's constant evaluator against clang's own), so each check finds what the
other does not; both sets are explained by the classes above and recorded, none is loosened away.

Mutation checks: a changed recorded type, category, integer and float value, a dropped record and a dropped symbol each fail the suite;
v++ printing `long` for `int` in `write_type_claim` fails 3013 runs.

`src/scripts/cxx-sema.py` is deleted (its `--suites all`, `--why`, `--std` and selftest modes with it); the snapshot tool has the
RUN-line reader and clang's output parsers it needed.  `clang-metrics.json` had no reader and is deleted.

Left: `vcc-gcc-dg.py` and `vcc-torture-execute.py` (need the fetched work/testsuites/gcc and share torture_directives with the compile harnesses); `vcc-x86.py` stays because bitint, abi and runtime harnesses import it as a module and `--objcmp`, `--vlink`, `--fpcheck` have no vtest equivalent yet.

- T7, assembly contracts: `suite-asm-contracts.cpp`: `switch-bitsets` (10), `constant-control` (8), `slot-observable` (16, with the
  mutant that must be rejected) and `opt-rules-compile` (208 compiles).  `vcc-opt-rules.py`'s shape checks were off (`DIRECT_LEVELS`
  is empty since the direct emitter went), so it only compiled and ran the probes; they run in `suite vcc` (the callee-saved
  register check of its `_start` stub and `--tail-obj`'s R_AARCH64 relocation check have no replacement yet).  virgen's 101
  units are files under `src/test/vir/virgen`.

- T7, x86features: `suite x86features` (355 cases against src/test/x86features/expected.txt, taken once from clang; `x86native-test.c` is now the unit test `unit-x86native`).  The cases run on the pool's threads: the regression test of a bug found here (shared canonical macros kept -dM parameter tokens in a job's buffer, fixed in macro.cpp).
- T7, x86target: `suite x86target` (344: probes.txt = clang's verdicts and LLVM signatures taken once, the variadic programs linked with clang's callee and caller assembly in src/test/x86target/variadic, run natively); 0.5 s vs 10.7 s.  Not kept: the declaration-cache replay of the nested-target probe.
- T7, x86-intrinsics: `suite x86-intrinsics` and `x86-intrinsics-cxx` (2101 builtins; 211 as C++).  The programs are generated in C++ from the instruction and stencil tables (checked equal, whitespace aside, to the Python's for every row); clang's hashes and flags per builtin are src/test/x86intrinsics/clang-hashes.txt, taken once (641 programs are `-`: clang's does not run here, so they are only compiled).  `VTEST_DUMP=DIR` writes the programs, `VTEST_STRIDE=N` subsamples.
- T7, opt-debug: `suite opt-debug` (4 levels; llvm-dwarfdump --verify not kept).
- T7, x86-leaf-frame: `suite x86-leaf-frame` (12; the mixed-policy `--batch` cache replay, the signal-unwind probe and dwarfdump verify are not kept).
- T7, vir-x86: `suite vir-x86` (38: checks.txt directives over the vir_x86_*.c probes, expected outputs from clang -O2 taken once, allocator diagnostics, the C++ direct builder and its options; 0.3 s vs 14 s).  Not kept: the 55 cxx/run programs built with -fvir-cxx=only against clang++ (suite cxx-run runs them), the llvm tools.  vlink runs as a program of its own (a forked thread-pool process deadlocked).
- T7, native programs: `src/bin/vtest/native.{h,cpp}` links objects with vlink (in a forked child) against the host's glibc
  (crt files, libgcc, libc) and runs them: suites `interrupt` (24), `host-dispatch` (CRC32C/lexer SIMD combinations, probe
  built by v++ against libc++), `vlink-dyn` (30: six programs, five modes, outputs `src/test/vlink-dyn/*.expected` taken once
  from clang + lld, dynamic section read in process) replace `vcc-interrupt.py`, `vcc-host-dispatch.py`, `vlink-dyn.py`.  Not
  kept: clang's half of interrupt's diagnostic comparison, the `--qemu` baseline CPUs of host-dispatch, lld as the second
  linker of vlink-dyn.

- A64-vlink-glibc, done (2026-12-14, `tests/a64-vlink`): **vlink links arm64 glibc executables**, so the arm64 suites need no ld.lld.
  Shared objects of aarch64 are read (`dso.cpp`: `libc.so.6`, `ld-linux-aarch64.so.1`, `libgcc_s`, `libm`, GNU ld scripts as for x86-64),
  and a dynamic executable, PIE (`-pie`) or not, gets `.interp`, `.dynsym`/`.dynstr`/versions/`.gnu.hash`/`.hash`, `.dynamic`, a
  `.plt` of lld's AArch64 shape (a 32-byte header, 16-byte entries, `.got.plt` slots that hold the header's address) with
  `R_AARCH64_JUMP_SLOT`, `R_AARCH64_GLOB_DAT` for GOT slots of imports, `R_AARCH64_ABS64` for pointers to imports in writable data,
  copy relocations (`R_AARCH64_COPY`) for data and canonical PLT entries for the address of an imported function in a non-PIC
  executable (`arch/a64/ld/dynamic.cpp`, the shared parts in `ld/dynamic-executable.cpp`, which now take the relocation numbers and the
  PLT geometry from the target).  An ifunc defined in the link (global or local) gets a PLT entry and an `R_AARCH64_IRELATIVE`
  relocation (in `.rela.plt` of a dynamic executable, `.rela.iplt` between `__rela_iplt_start` and `__rela_iplt_end` of a static one);
  every reference to it, including its GOT slot, is to the entry.  A script-less arm64 link now has the default layout (lld's, as
  x86-64's), so a static `libc.a` link works: `__init_array_start` etc., `.eh_frame` references from `crtbeginT.o` (to the start of
  the merged records), weak undefined thread-locals (libc.a's `setlocale`: offset 0).  Not done: TLS against a symbol of a shared object
  (an error, as for x86-64), TLSDESC/GD for a shared object or `-shared` (relaxed to local-exec in an executable, as before),
  `-static-pie`, BTI/PAC PLT variants, x86-64's own IRELATIVE (a static x86-64 libc.a link).  Kernel links (scripts, `-shared`) are
  unchanged.  **Verified only under qemu-aarch64 on an x86-64 host** (no arm64 hardware here): `VTEST_QEMU=1 vtest suite` vcc 517 (-O0..3),
  gcc 1614, tcc 103, inline 84, alias 45, cxx-run 2885 (-O0, -O1, -O2, -O3), eh 43, cxx-abi 20, abi 39, bitint 68 + 5 xfail, atomic 3, gcc-dg
  1809 + gcc-execute 117 (-O0): the same counts as with ld.lld.  `vtest suite vlink-dyn` on arm64: 46 cases (its six programs, `ifunc`
  and `tls` which are arm64's, five dynamic modes and a static one; the expected outputs are the x86-64 ones where the program prints
  the same, checked by running the same objects linked by ld.lld, `VTEST_LINKER=ld.lld`).  `--pie` of `vtest suite` does not reach
  arm64's link line, so PIE on arm64 is covered by vlink-dyn's pie, pic, now and rdyn modes only.

- T6 native arm64, in progress on branch `tests/t6-arm64` (2026-12-14).  vtest builds for an aarch64 Linux glibc host
  (`host.cpp`: the target's triple, crt files and libgcc by CPU: `/usr/lib/aarch64-linux-gnu`, or the cross sysroot
  `/usr/aarch64-linux-gnu` + `/usr/lib/gcc-cross/aarch64-linux-gnu`; `c_native_flags` takes `--target` from the host;
  vcc's own `<arm_neon.h>` etc. and gcc's `<unwind.h>` (last in the search) on arm64).  **Every arm64 program is
  linked for the system's loader and run as its own process (`vtest build --native-all`), not by the
  in-process loader (no R_AARCH64 loader was written: the system loader is as fast, and needs no icache handling).
  The link was ld.lld's until vlink learned arm64 glibc executables (2026-12-14, branch `tests/a64-vlink`: below);
  `VTEST_LINKER=ld.lld` selects it again, for `vtest suite` and for `vlink-dyn`, as the oracle.**
  `VTEST_QEMU=1` on another CPU makes the host an arm64 one and runs each image by `qemu-aarch64 -cpu max -L SYSROOT`
  (an opt-in edge case; `VTEST_QEMU_SYSROOT` picks the sysroot).  What differs from x86-64 is data next to the tests:
  `NAME.aarch64.expect` / `.aarch64.symbols` (`--bless` on an arm64 target writes only those; every one was checked
  against clang's aarch64 run or clang++'s symbols: 24 vcc and abi C tests equal clang's output, 11 C++ outputs equal,
  24 of 25 symbol lists equal, the 25th is a -fexceptions test where only the unwinder-support symbols differ),
  `skip-aarch64.tsv` (drop, xfail, and `unlist` of an x86-64 entry) per suite directory, `xfail-aarch64.tsv` (cxx-run).
  `vcc-requires: el1` (never met) marks `builtin-sme-length.c`, a privileged-register test only the old qemu-system runner could run.
  **Verified under qemu-aarch64 on an x86-64 host, not on arm64 hardware** (this machine has no arm64 host; the CI arm64
  job is the first native run): at -O0..3, 0 failed: vcc 517, gcc 1614, tcc 103, inline 84, alias 45, gcc-dg 1806 (-O0..2),
  gcc-execute 117 (-O0), cxx-run 2885, eh 43, cxx-abi 20, abi 39, bitint 68 (+5 xfail), atomic 3.  x86-64 native
  results unchanged (vcc 532, cxx-run 2880, abi 43, ...).  `src/ci-tests.cmake`: the arm64 job's `ctests*`,
  `abi`, `abi-cxx-vir`, `eh` entries are now `vtest-c-O0..3`, `gcc-dg-O0`, `cxx-run`, `abi`, `abi-cxx-vir` (cxx-abi), `eh`,
  `atomic`, `bitint`.  Still Python on the arm64 job, with the reason: `runtime-exceptions` (tests vcc-ctests.py's
  qemu-system runner, which the asan, tsan, macos and musl jobs still use), `vir-run-check` (ported to arm64 afterwards: see "T8 hostenv" below),
  `vlink-msvc-cmdline` (`vccd`, `vref` and `eh-lsda` moved to vtest suites in T7 rest, below).  Not done: macOS arm64 (no host to test on; the Darwin loader and `-S` harness
  `vcc-darwin-s.py` remain), `vcc-ctests.py` / `test-runtime-exceptions.py` / `test-runtime-oracle.py` are not deleted
  (vcc-ctests.py is imported by vcc-same.py, vcc-darwin-s.py, vcc-abi.py, cxx-c-suites.py, vcc-mutate.py, debug-coverage.py,
  x86host.py and the asan, tsan, macos and musl ci_test entries).  New findings (TODO.md "arm64 under vtest").


vref-test: now `vtest suite vref` (T7 rest, below); the binding snapshots are the `vref-bindings` suite.

## T8 end state (2026-12-14, branch `tests/t8-cleanup`)

Measured: `cd src && ctest --preset vtest -j 8` (87 tests: every vtest suite, check and unit test of the x86-64 job,
cxx-run at -O0..3 included): **120 s wall** (second run, nothing else on the machine; 197 s on the first run while
a build ran beside it), all 87 pass.  `vtest check all` 0.4 s, 0 failed.  The first run found one real failure,
`vlink-pe-bad` (533 cases): a suite that wrote generated inputs into its output directory lost them to `rm -rf`
under ctest's `-d` (and wrote them to `./(null)` without `-d`, which had been committed); `suite_main` now chooses and
makes the directory before collecting.

Status by step:

| step | state |
|---|---|
| T0 | baselines for vcc-x86 and the generic job measured; the rest by the numbers in the commit messages of T4-T7 |
| T1-T4 | done (`vtest collect|suite|run`, `.expect`/`.symbols`/`.stderr`, bless, cxx-run) |
| T5 | done: gcc, gcc-dg, gcc-execute, tcc, inline, alias, vcc suites; `vcc-x86.py`, `vcc-gcc-dg.py`, `vcc-torture-execute.py` deleted |
| T6 | arm64 done through the system loader and vlink (ld.lld only as `VTEST_LINKER`'s oracle), verified under qemu-aarch64 only (no arm64 host here); open: macOS arm64 (no host) |
| T7 | done for the VIR, records, diag, C++ front end, native, asm and check families (106 scripts deleted); open: the `cxx-sema` claim modes that need clang, onboarding's render and SARIF layers inside `vcc-mutate.py` |
| T8 | stale references retargeted (AGENTS.md command list, `.github/workflows/x86.yml`, `src/scripts/refactor.py`'s checks, TODO.md and the plans); `src/scripts/vtestlib.py` and the 105 other scripts are gone.  `vcc-ctests.py` stays for the asan, tsan, macos and musl entries and for the scripts that import it (`vcc-same.py`, `vcc-darwin-s.py`, `vcc-abi.py`, `cxx-c-suites.py`, `vcc-mutate.py`, `debug-coverage.py`, `x86host.py`); `src/scripts/hostenv.py` was kept at first and deleted afterwards ("T8 hostenv", below); no `src/scripts/vtestlib.py` remains.  Sanitizer presets: `ctest --preset asan|tsan|tsan-vccd|musl|macos|msvc` exist; not run here |

Unreferenced scripts: the 16 that nothing named (`alloc-compare`, `cxx-deep`, `cxx-libcxx-tests`, `frame-sizes`, `libcxx-build`, `test-vcc-small`, `vcc-bodies`, `vccdm`, `vcc-kbuild`, `vcc-kernel-time`, `vcc-mulconst-parity`, `vcc-opt-cost`, `vcc-x86-unwind-locals`, `vir-clones`, `vld-rcmp`, `vlink-msvc-directives`) are deleted (in git history); a rescan of `src/scripts/**/*.py` for their basenames in the CMake files, AGENTS.md, ci, .github, bench, src/tools, doc and TODO.md finds no other.

`ctest --preset generic -j 8` (109 tests, 79 s wall; it runs without work/ corpora here): 106 pass.  Failures found and
fixed: `cxx-spec-refs` (a `[ext:clang]` comment in `decl-specifier.cpp` named no extension: now `[impl.clang]`) and
`cxx-syntax-views` (it read `work/spec` while `generic.spec` was still fetching it: now `FIXTURES_REQUIRED spec`).  Open,
recorded in TODO.md ("cxx-lint baseline"): `cxx-lint` reports 196 files over `src/scripts/cxx-lint-baseline.json`, mostly the
new vtest sources and `src/test/codegen-units` (designated initializers, C arrays, `?:`, `reinterpret_cast`, module
namespace functions) from the parallel branches.

Not run in this session: `ctest --preset arm64`, `macos`, `musl`, `msvc`, `asan`, `tsan` (other hosts or sanitizer builds), anything under `work/` (kernel, PostgreSQL, V8, Skia, Stockfish, the fetched suites).

- T7 rest, eh-lsda (branch `tests/t7-rest`): `vtest suite eh-lsda` (`suite-eh-lsda.cpp`, a check suite: a case runs in a
  forked child, as `cxx-apple`, because `-fvir-report` writes to the process's stderr) replaces `vcc-eh.py` and
  `lsda.py`.  Per `src/test/eh/cxx_*.cpp` (37): the `// eh-prebuilt:` / `// eh-refused:` markers (8 files, 32 lines)
  against `-fvir-report` at the run's level, and the object at -O0 read in process (the .eh_frame FDEs, their LSDAs
  and the type tables by relocations) as handlers per function, `catch T`, `catch ...`, `filter(T, ...)`, compared
  with `NAME.lsda`, which is clang++'s, taken once by `vtest snapshot eh-lsda` (never `--bless`, which would record
  vcc's).  Verified: the reader's output on clang++'s objects equals lsda.py's clauses for all 37; the Python's
  verdict was 37/37 with 11 call-site/cleanup-region notes, which are not compared (they were never failures);
  the suite passes for x86-64 and, with `VTEST_QEMU=1` (an arm64 target, compile only), for aarch64; a corrupted
  `.lsda` line and a corrupted marker each fail.  The old script's C-test half had been replaced by `vtest suite eh`.
  ctest `eh-lsda-O0..3`; the arm64 job's `eh-lsda` entry runs it.

- T7 rest, vccd (branch `tests/t7-rest`): the 13 remaining cases of `vccd-test.py` are in `vtest suite vccd` (now 37 cases,
  `suite-vccd.cpp`, each against a private vccd): peer-other-user, autostart-default-socket, killed-client-no-output,
  win64-cross-build-through-the-shim, two-groups-share-caches, edit-seen-by-build-started-while-another-runs,
  unedited-files-hit-the-cache-for-a-new-build, own-warnings-reach-client, header-warning-dedup, records-replaced-per-tu,
  links-in-process-independent, link-machine-reset, link-tls-reset.  The second-user case is dropped at collection
  without passwordless `sudo -u nobody`, the Windows one without a MinGW sysroot or `libvccrt.a` (`-DVCC_WIN64=ON`, paused) and
  runs the program under Wine when there is one; the Python skipped both here too.  Verified: the Python (11 pass, 2
  skip) and the suite (35 pass, 2 dropped, 8.7 s) agree per case; eight mutated expectations (counts, a summary text,
  the stat-equality rule, a missing object) each fail their case.  The Windows case is not run here (no `libvccrt.a`),
  so its C++ is unverified.  `vccd-test.py` is deleted; the asan and tsan-vccd jobs run the suite (tsan-vccd gained it).

- T7 rest, vref (branch `tests/t7-rest`): `vtest suite vref` (`suite-vref.cpp`, a check suite of 5 cases: c-single-file
  (10 operations, refs, 8 refusals), recipe-pair-columns, recipe-guards, recipe-outline, rename-symbol-cxx) replaces
  `vref-test.py` (39 steps).  vref stays the separate build (`cmake --build --preset vref`; vref is itself a Python
  tool that drives `vref-lib/v++`; the suite has no cases without it).  Each patch is applied in process by a small
  unified-diff applier (context checked) in place of `git apply`, the patched C and C++ is compiled by vcc and run
  natively (`native_link_and_run`) in place of `cc`/`c++`.  Verified: the Python and the suite both pass on this
  build (39 steps; 5 cases, 0.9 s); mutated expectations (an expected rewrite, the outline, the renamed
  destructor, a refusal that no longer refuses, the program's exit status) each fail.  ctest: `build-vref` (fixture) and
  `vref`; the arm64 job's `vref` entry runs the suite after its `build-vref` fixture.

## T9: vcc-ctests.py retired (branch `tests/retire-ctests`, 2026-12-14)

- asan and tsan: `ctests-vcc` (`src/scripts/vcc-ctests.py --suite vcc`, `VCC_TIMEOUT_SCALE=6`) became `vtest-vcc` (asan also `-O 1`) running
  `vtest suite vcc` from the sanitizer tree (`vcc-asan`/`vcc-tsan` presets build vtest).
- musl: dropped, with the reason: vtest's loader is glibc's (`VCC_HOST_GLIBC`, src/CMakeLists.txt), so the C suites cannot run on a musl
  host.  The job keeps what needs no loader: `task-test`, `virtest --selftest`, and `v++ -c` at -O0..3 plus a vlink link of a program
  (not run).  Coverage lost: vcc's arm64 code generation as built by clang on musl, run over the C suites.
- macos: `vtest suite vcc` at -O0..3 (2026-12-15, TODO.md T-darwin-vtest); the asan and tsan trees are still `src/scripts/vcc-ctests.py`.
  vtest builds on macOS: Mach-O images linked by vlink and run as a process each, no in-process loader.  `vcc-ctests.py` is reduced to the runner
  proper (`suite_flags`, `reference`, `one`, `init`, main); what is shared is `src/scripts/ctests_lib.py`.
- Importers (`vcc-abi.py`, `cxx-c-suites.py`, `cxx-run-flags.py`, `x86host.py`, `debug-coverage.py`, `vir-failures.py`, `vcc-win64.py`)
  load `ctests_lib.py`; `refactor.py` and `vir-passes.py --bisect` run `vtest suite` instead.  `vcc-ctests.py`,
  `test-runtime-exceptions.py` and `test-runtime-oracle.py` stay for macOS until a Darwin vtest exists.
- Verified here (x86-64 glibc): `vtest suite vcc` in the vcc-asan tree at -O2 and -O1 (532 passed each) and `suite cxx-run -O 2` with
  `VCC_VMREG_CHECK=1` (2880 passed, 1 xfail), in the vcc-tsan tree `suite vcc` (532 passed); `ctest --preset vtest -L fast`
  57/57.  Not run: `ctest --preset asan|tsan|musl|macos` as presets (only their commands), anything on arm64, musl or macOS.

## T8 hostenv: src/scripts/hostenv.py retired and vir-run-check on arm64 (branch `tests/hostenv`, 2026-12-14)

- `vtest suite vir-run-check` runs for the aarch64 target (an arm64 host, or `VTEST_QEMU=1`): flags from `c_native_flags`, the caller
  compiled for the host's triple, linked by vlink and run by the system loader (qemu here).  The Python took the C return types from
  clang's AST (arm64 leaves the upper half of a 32-bit-or-narrower result undefined, so those results compare in their low half);
  the suite asks v++: `--vcc-layout-checks -fsyntax-only` prints each function's type with typedefs resolved, and a function whose
  type is not printed (a vector's) counts as narrow.  The suite prints `N calls in M TUs` (each case leaves a `.calls` file: it runs
  in a child process) and fails when nothing was checked.  Under qemu-aarch64: 8031 calls in 473 TUs, 0 differ, 71 s at -j 4;
  `src/scripts/vir-run-check.py` on the same tree and target: 7505 calls in 414 TUs, 0 differ, 33 s (other argument samples; clang's
  AST dump failing on some TUs the suite checks; the suite also compiles each TU twice).  x86-64: 8024 calls in 474 TUs, 0 differ.
  `src/scripts/vir-run-check.py` and the `vir-run-check-a64` CI entry are gone (the arm64 job runs `vtest suite vir-run-check`).
- `src/scripts/hostenv.py` (162 lines, ~57 importers, each using a different piece) is split by concern, so a script imports only what it
  uses and none carries the rest.  This is not a rename: the pieces are single-purpose, the old module's git-worktree probing, Wine
  and cmake code no longer load for a script that only wants `llvm('clang')`, and the total is smaller (143 lines, `cmake_build`
  included).  `src/scripts/llvmtools.py` (26 lines: `llvm(tool)`), `src/scripts/paths.py` (29: `BUILD`, `WORK`, `SPEC`, `KTREE`, `PPREF`,
  `ASREF`, `LINUX`, `R`), `src/scripts/winehelp.py` (71: MinGW sysroot, Wine prefix and server; the ten Windows harnesses),
  `src/scripts/cmakebuild.py` (17: `cmake_build`, for `refactor.py`, `vbench.py`, `vir-coverage.py`).  Not inlined: the 40 scripts that
  need `BUILD` would each copy a platform-dependent expression, and `WORK`'s git-common-dir lookup is not a one-liner.
- **Final design (branch `tests/no-hostenv`)**: `llvmtools.py`, `paths.py` and `cmakebuild.py` are deleted too; environment discovery is
  data, not code.  Each script defines what it uses with one `os.environ.get(..)` and a default relative to itself: `VCC_BUILD`
  (default `build/linux/src`; `build/src` on macOS), `LLVM` (the reference LLVM's prefix, default `/usr`; a tool is `LLVM_BIN + '/clang'`),
  `VCC_SPEC`, `VCC_KTREE`, `VCC_PPREF`, `VAS_REF`, and `VROOM_WORK` for work/.  The one shared helper is `src/scripts/work_dir.py`
  (`work_dir()`, 17 lines): a git worktree has no work/, so the main checkout's is found through `git rev-parse --git-common-dir`,
  which is not a one-liner.  `winehelp.py` stays (the Windows harnesses only; paused) and imports only `work_dir`.  ctest sets
  `VCC_BUILD=${OUT}` for the CI entries (`src/ci-tests.cmake`).  `cmake_build` is gone: `vir-coverage.py` and `vbench.py` call
  `cmake` directly, `refactor.py` keeps a local 10-line `cmake_build` over `cmake --preset vcc -B TREE -DVCC_OUT=..` (it builds other revisions
  into other trees, which a plain `--build --preset vcc` cannot).  The variable is `VCC_BUILD`, not `VROOM_BUILD`: `vtest check lint`,
  `rename-table.py` and the ci entries already read it.
- Importers that nothing in AGENTS.md, CI or another script names but that a plan or TODO.md cites by name (`vcc-csmith.py`,
  `vcc-cproc.py`, `vcc-optaudit.py`, `vcc-small.py`, `vcc-vir-corpus.py`, `optimizer-limits.py`,
  `sqlite/vir-x86*.py`, ...) were migrated, not deleted: a document points at each.  (`vcc-kefir.py`, `vcc-libc-test.py`, `vcc-verify.py`, `vcc-torture-compile.py` were deleted on the other side of the merge.)
- Checked: every changed script compiles (`py_compile`) and imports; run and equal to the pre-change output: `vcc-driver.py` 232/370,
  `vlink-pe.py` 74/74, `vnm-coff.py` 7672/7672, `cxx-spec.py --help`; run on the new tree only (the old
  tree had no build beside it): `vir-alloc.py` 27/27, `var-cmp.py coff -n 3` 3/3, `vas-mutate.py -n 200` clean, `vcc-diag-catalog.py`,
  `vcc-explain.py` 11/12 (one page, `ext_typecheck_convert_int_pointer`, not a vcc id; not looked into), `vcc-abi.py --target win64`
  through `winehelp` (23 pass, 5 xfail, 7 fail: Windows long double, paused).  `vcc-volatile.py` 0/66 before and after.  Not run:
  everything that needs `work/` projects, the kernel tree, macOS, the Wine-heavy `vcc-win64.py`/`vccrt-test.py` (its
  `src/runtime/build.sh` fails on x87 long double as before), `vlink-macho.py`, `vcc-same.py`, `vbench.py`, `refactor.py`'s and
  `vir-coverage.py`'s `cmake_build` path.

## T10: the last CI Python harnesses (branch `tests/last-py`, 2026-12-14)

Replaced, each checked once against the Python (same verdict per case), mutation-checked, and deleted in the replacing commit:

- `vperf-test.py` is `src/test/codegen-units/perf-lifecycle.cpp` (ctest `unit-perf-lifecycle`, a `codegen_unit`): the perf syscalls mocked, 40 threads, a failing second open.  Removing the close of the cycles descriptor in `host-posix/host/performance-counters.h` fails its `opened == closed` assertion.
- `test-torture-directives.py` (and `torture_directives.py`, which only it and `vcc-torture-compile.py` used) is `vtest suite gcc-directives`: 40 cases on the C++ DejaGnu subset (`gcc-directives.cpp`) that the GCC suites really use, which the Python tested a copy of.  The Python's `action` parameter has no C++ twin (the action comes from `dg-do`), so those cases are re-expressed; the target-selector cases are dropped on a non-x86-64 host at collection.  Two mutations (a capability removed from the list, `dg-skip-if` made applicable) fail two cases.
- `vlink-msvc-cmdline.py` is `vtest suite vlink-msvc-cmdline` (30 cases: the 6 link-with-both-linkers cases need lld-link, the whole suite clang and llvm-ar; llvm-readobj is replaced by reading the PE headers in process).  The Python and the suite agree (0 failures each).  Three mutated expectations fail.
- `msvc-run-tests.py`: its Linux half (`--emit`) and its verdict (`--judge`) are `vtest msvc-run emit|judge` (`msvc-run.cpp`) and `vtest suite msvc-run` (judge cases and the selection; the list of known failures is gone since 2026-12-16).  `sources.txt` is byte-identical to the Python's for -n 5, 7, 100, 150, and the judge's output and exit status are identical on 7 result files.  The Windows runner cannot run vtest, so the workflow's verdict moved to a new Linux job `judge` (the `cross` job puts its vtest in the archive).  The Python's local-VM modes (`--on-windows`, the VM `scp`/`ssh` run) are gone with it.  **Not executed here**: `.github/workflows/msvc.yml`'s new job and the artifact hand-off (no GitHub runner); the Windows side.
- `src/scripts/test-libc-test.py`, `test-kefir.py`, `test-verify.py` with the drivers they tested (`vcc-libc-test.py`, `vcc-kefir.py`, `vcc-verify.py`) and `vcc-torture-compile.py` are deleted without a port.  Reason: CI only ran the unit tests of the Python (command-line and contract logic), the drivers themselves were developer tools over fetched corpora (`work/testsuites`, not in CI), and the torture-compile corpus is covered by `vtest suite gcc` / `gcc-dg`.  They are in git history; TODO.md T20 (clang `-verify`) says it is to be redone as a vtest suite over recorded clang verdicts.  `src/scripts/kefir-source.json` (the corpus's provenance) stays.

Kept, with the reason: `src/scripts/msvc-self.py` is a build driver for the Windows job, not a test (it compiles vcc's 660 sources for x86_64-pc-windows-msvc, builds `libvccrt.a` and writes the archives the `.ps1` scripts expect, with VM and SDK-link modes).  It needs the MSVC and Windows SDK headers of a Windows runner (`build/msvc-win`), which this machine lacks, so a port could not be run here; it is the one Python step left in `msvc.yml`'s Linux half.

## Python left (branch `tests/less-python`, 2026-12-14)

Goal: as little Python as possible, ctest dispatching what is left.  Before: 159 `.py` files (src/scripts/ 128,
src/tools/ 27, src/bin and src/test 4).  After: 38 (src/scripts/ 20, src/ 18).  The CI and ctest entries that still run
Python: `ci-tests.cmake`'s `runtime-exceptions`, `runtime-oracle-harness`, `rename-table`, `msvc.archives`
(`msvc-self.py`) and the macOS `ctests*` and `vlink-macho`; the build's `gen-builtin-registrations.py`,
`vcc-builtins.py --check-clang-reader`, `vref.py` and `fuzz-diff` (`pp-diff.py`); `fetch-testsuites.sh spec`'s
`cxx-spec.py` and `itanium-abi.py`.  The one workflow step that calls Python itself is `stockfish-bench.yml`'s
`compare.py` (manual, measuring on a quiet runner).  `src/scripts/pg/cc` is Python too (no `.py` suffix), a build wrapper.

### Ported or merged (each checked against the Python once, deleted in the same change)

| Python | Now | Verified |
| --- | --- | --- |
| `src/scripts/vtest-test.py` | `vtest suite vtest-self` (ctest `vtest-self`) | the 9 cases and 2 side checks pass; `segv.c` expecting signal 9 fails it |
| `src/scripts/vcc-volatile.py` | `vtest suite volatile` (ctest `volatile`) | the Python (run with `--target=aarch64-linux-gnu`; on x86 it counted nothing) gives 61/66 with 5 failing (function, level) pairs, the suite the same; those 5 are listed in `suite-volatile.cpp` with the counts they give today: an unlisted failure, a listed one that changes, or one that is fixed fails the suite (a bug found by the port, not fixed here) |
| `src/scripts/vcc-explain.py` | `vtest suite explain` (ctest `explain`) | 12 pages pass; a page whose wrong example is made valid fails |
| `src/scripts/vir-alloc.py` (test mode) | ctest `vir-alloc-NAME`: `viralloc FILE` per `src/test/vir-alloc/*.vir` (`file(GLOB)` in `tests.cmake`, no C++) | 27 files pass.  `random`, `mutate`, `time` not ported (generated functions and measurements; the checker's mutants are `vtest suite vir-mutate`) |
| `src/tools/check-no-conditional-operator.py` | `vtest check conditional-operator` (fixture `src/test/check/conditional-operator`), the pre-commit hook, ctest `check-conditional-operator` | tree clean; the fixture (`?` in comment, string and character literal passes, `?:` and `? :` fail) is its selftest |
| `src/scripts/pg/test-cc.py` | `src/scripts/pg/test-cc.sh` (ctest `pg-cc-contract`) | passes; `VCC_PG_FALLBACK=1` fails it |
| `src/scripts/pg/test-speed.py` | deleted with `src/scripts/pg/speed.py`, whose accounting it tested | - |
| `src/scripts/test-runtime-oracle.py`, `test-runtime-exceptions.py` | one file, `src/scripts/test-vcc-ctests.py` (`OracleTests`, `RuntimeExceptions`), same ctest names | 10 oracle tests pass; the exceptions test needs the arm64 image (`/usr/bin/llvm-objcopy`) and fails the same way here before and after |
| `src/scripts/msvc_common.py`, `src/scripts/cxx-json.py` (three functions) | inlined into `msvc-self.py` and `stockfish/run.py` | `py_compile`, `run.py --help` |
| `src/scripts/win64-native.py`, `.github/ci/win64-native-allow.txt` | deleted, with `win64.yml`'s `native` job | its producer (`vcc-win64.py --export`) is gone and the workflow is `if: false` |

### Deleted (in git history), by family


- **project drivers** (29): developer driver of a project that is not in the tree (work/..., fetched or cloned; V8 agents stopped 2026-11-29), no CI; vtest has the in-tree twins (cxx-run, cxx-prefix, vccd, stress).  `ffmpeg/run.py`, `ffmpeg/win64.py`, `highway/run.py`, `llvm/link.py`, `llvm/run.py`, `llvm-test-suite/run.py`, `micro/gen.py`, `pg/speed.py`, `pg/test-speed.py`, `skia/dm.py`, `skia/prefix.py`, `sqlite/mix.py`, `sqlite/run.py`, `sqlite/vir-edits.py`, `sqlite/vir-x86.py`, `sqlite/vir-x86-swap.py`, `sqlite/win64.py`, `stockfish/cache.py`, `stockfish/prefix.py`, `stockfish/threads.py`, `stockfish/vccd-prefix.py`, `stockfish/vccd.py`, `v8/bench.py`, `v8/link.py`, `v8/roots.py`, `v8/run.py`, `v8/vcc-cc.py`, `vcpkg/build.py`, `zlib/run.py`.
- **windows** (14): Windows x64 / MSVC harness: Wine or a Windows VM, the win64 workflow is `if: false` since 2026-12-03 and its exporter is gone; the in-tree parts are vtest suites (vlink-pe-bad, vlink-msvc-cmdline, msvc-run).  `cl-errors.py`, `msvc-diag.py`, `msvc-same.py`, `msvc-same-wine.py`, `vcc-abi-generated.py`, `vcc-msvc-interop.py`, `vcc-msvc-throw.py`, `vccrt-test.py`, `vcc-win64.py`, `vlink-pe.py`, `vnm-coff.py`, `win64-native.py`, `win64proj.py`, `winehelp.py`.
- **kernel+clang parity** (25): developer driver over the kernel tree or another corpus of work/ that has clang or another host tool as the oracle; no CI, no in-tree input.  `kprof.py`, `var-cmp.py`, `vas-corpus.py`, `vas-diff.py`, `vas-enc.py`, `vas-mutate.py`, `vcc-asdiff.py`, `vcc-cachekey.py`, `vcc-cbatch.py`, `vcc-cproc.py`, `vcc-csmith.py`, `vcc-darwin-s.py`, `vccd-cc.py`, `vccd-sample.py`, `vcc-emit-stats.py`, `vcc-fpcheck.py`, `vcc-obj.py`, `vcc-optaudit.py`, `vcc-same.py`, `vcc-small.py`, `vcc-tsvc.py`, `vcc-vir-corpus.py`, `vlink-pool.py`, `vobjcopy-any.py`, `x86host.py`.
- **benchmarks** (12): measurement or report script (profiles, counts, coverage), not a test; the numbers it printed are in the plans.  `cxx-fe-bench.py`, `cxx-profile.py`, `host-syntax.py`, `optimizer-limits.py`, `perf-diff.py`, `quality.py`, `record-passes.py`, `sched-measure.py`, `vbuild-test.py`, `vir-coverage.py`, `vir-failures.py`, `vir-passes.py`.
- **diag** (11): checks that clang is the oracle for, or catalogues; the in-tree parts are vtest suites (diag, onboarding, abi, builtin-consistency, debug-coverage).  `debug-coverage.py`, `diag-render.py`, `sarif-check.py`, `vcc-abi.py`, `vcc-builtins-consistency.py`, `vcc-builtins-demand.py`, `vcc-diag-catalog.py`, `vccd-pch.py`, `vcc-driver.py`, `vcc-mutate.py`, `vcc-pch.py`.
- **cxx drivers** (8): C++ front end driver against clang over fetched corpora (work/testsuites) or covered by `vtest suite cxx-run|cxx-mangle|cxx-sema`.  `cxx-c-suites.py`, `cxx-lex.py`, `cxx-libcxx-builtins.py`, `cxx-mangle.py`, `cxx-mangle-same.py`, `cxx-run-flags.py`, `cxx-thread.py`, `cxx-x86.py`.
- **misc dev** (13): one-off migration (tree moves, walker templates, CamelCase renames, defines) whose plan step is done, or a corpus seeder for work/linux; src/tools/refactor/modernize.sh and migrate.sh went with refactor.py (their engine).  `refactor.py`, `src/bin/lextest/lexdiff.py`, `src/test/fuzz/gen-corpus.py`, `src/tools/refactor/auto-sizeof.py`, `src/tools/refactor/defines.py`, `src/tools/refactor/namespace.py`, `src/tools/refactor/rename-definitions.py`, `src/tools/refactor/rename-fixup.py`, `src/tools/refactor/rename-tokens.py`, `src/tools/refactor/testrename.py`, `src/tools/retarget-paths.py`, `src/tools/walker-single.py`, `src/tools/walker-template.py`.

Gates dropped without a port (each had an input in the tree but ran only by hand, no CI; the Python is in git
history if one is wanted again, as a vtest suite): `vcc-driver.py` (command lines against clang's predefines and
`-###`), `vcc-pch.py` and `vccd-pch.py` (src/test/pch), `vas-enc.py` (encodings against llvm-mc; `vtest suite vas-obj`
covers objects), `var-cmp.py coff` (ar against llvm-ar on generated members), `vlink-pe.py` (against ld.lld;
`vlink-pe-bad` and `vlink-msvc-cmdline` cover the rest), `vcc-fpcheck.py` (kernel TUs), `vcc-mutate.py`'s
diagnostics corpus (`vtest suite onboarding` and `diag` cover the contracts), `vcc-abi-generated.py`.

### Kept (20 in src/scripts/, 18 in src/), with the reason

| File | Reason |
| --- | --- |
| `src/scripts/vcc-ctests.py`, `ctests_lib.py` | macOS job's runner of `src/test/vcc` (vtest's loader is glibc's and does not build on macOS), also the oracle logic the unit tests below test |
| `src/scripts/test-vcc-ctests.py` | unit tests of the above (ctest `generic.runtime-oracle-harness`, `arm64.runtime-exceptions`) |
| `src/scripts/vlink-macho.py` | macOS job: vld's Mach-O output linked and run, needs macOS |
| `src/scripts/msvc-self.py` | build driver of the Windows job (not a test): vcc's 660 sources for x86_64-pc-windows-msvc, VM and SDK-link modes; needs the Windows SDK headers of a runner |
| `src/scripts/stockfish/compare.py`, `run.py` | `stockfish-bench.yml` (manual): vcc at several refs against clang++ in one run, needs the network and a quiet runner |
| `src/scripts/vcc-builtins.py` | `src/CMakeLists.txt`'s `--check-clang-reader` of the generated builtin tables (the reader needs clang's libraries) |
| `src/scripts/cxx-sema-snapshot.py` (+ `cxx-parse.py`, `cxx-pp.py`) | `vtest snapshot cxx-sema`: records clang's facts again through libclang's Python binding (ctypes), the only place clang runs for the cxx-sema suite; the other two are the helpers it imports |
| `src/scripts/clangdiag.py` | `vtest snapshot diagids` and `gen-cplusplus-data.py`: parses clang's Diagnostic*.td |
| `src/scripts/cxx-spec.py`, `itanium-abi.py` | `fetch-testsuites.sh spec` makes `work/spec` with them (CI's `spec` step): LaTeX to Markdown, 1400 lines of text handling |
| `src/scripts/vcc-diff.py`, `vcc-sema.py`, `work_dir.py` | AGENTS.md's stated gate for `frontend/pp/` and `frontend/c/` (token parity and sema against clang over the kernel's TUs; needs `work/linux` and clang's references); `vbench.py` imports `vcc-diff.py`, `work_dir.py` is their shared helper |
| `src/scripts/kbuild.py`, `boot-test.py` | the kernel test project: cold build with phase timing (`vccd-kbuild.sh`), boot of Debian in QEMU |
| `src/scripts/vbench.py` | the performance gate (`vbench.py gate`: instructions against the merge base, budget 1 %), needs `perf` and a base build |
| `src/bin/vref/vref.py` | a product (the refactoring preview tool the vref suite tests), copied into the build tree |
| `src/test/fuzz/pp-diff.py` | cmake target `fuzz-diff`: v++ against `clang -E -P` on fuzz inputs, needs clang |
| `src/tools/rename-table.py`, `field-uses.py` | `rename-table --selftest` runs in CI (ctest `rename-table`); `field-uses.py` is the reader of its `--fields` mode |
| `src/tools/gen-*.py` (14) | generators of checked-in files from clang (`gen-builtin-registrations`, `gen-builtin-sema`, `gen-cplusplus-data` (uses Python's `unicodedata`), `gen-cpu-supports`, `gen-cxxpredef`, `gen-explain`, `gen-fmttab`, `gen-libbuiltins`, `gen-msvcdata`, `gen-ppdata-order`, `gen-spec-examples`, `gen-x86features`, `gen-x86native`, `gen-x86stencils`): run by hand when clang moves, the generated file says which |

src/scripts/ is over the 15 the step aimed for by five, each with a reason above and no port yet: `vcc-sema.py`,
`vcc-diff.py` (+ `work_dir.py`) and `vbench.py` are the C front end's and the performance gates;
`cxx-pp.py` and `cxx-parse.py` exist only for `cxx-sema-snapshot.py`.  A vtest suite for the kernel parity
(it needs the clang references of `work/ppref`) would remove four.
