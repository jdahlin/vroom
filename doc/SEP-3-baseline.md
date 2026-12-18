# SEP-3 S0 baseline: what CTest registers

Taken 2026-12-18 on `8ddb1bea7e` (main), `cmake --preset vcc` on x86-64 Linux,
then `ctest --show-only=json-v1` (nothing built).  Partial: the inventory
below is done; the timing and cost measurements of S0 are not.

## Registered tests: 387

Labels (a test has several): fast 197, vtest 123, x86 102, generic 96, vir 85,
arm64 48, checks 36, unit 28, packages 18, check 11, passes 10, asan 8,
windows 4, tsan 3, gcc 3, macos 3, apple-clang 3, musl 3, speed 1, msvc 1.

Properties set, by number of tests: LABELS 387, WORKING_DIRECTORY 387, TIMEOUT
322, PROCESSORS 174, ENVIRONMENT 162, SKIP_RETURN_CODE 116, COST 50, DEPENDS 48,
FIXTURES_REQUIRED 41, PASS_REGULAR_EXPRESSION 33, RESOURCE_LOCK 16,
FIXTURES_SETUP 11, DISABLED 1.

Commands that the JSON names (162 of 387; the rest are generator-expression
targets): `sh` 120, `clang++` 28, `cmake` 14.  The 28 `clang++` entries are to
be checked against `doc/PLAN-no-clang-in-tests.md` (they may be the host
compiler of the unit tests).

## Collection (`vtest collect SUITE`, all 80 suites)

Same revision, `vtest` built with `--target vtest` (32 s, `-j 6`), one run
per suite under `taskset -c 2-7`, warm file cache, one sample (no noise
estimate yet).  Per-suite wall, user time and peak RSS are in the
`collect.tsv` of that run (not checked in).

- 34544 cases listed in total; summed wall time 0.37 s.
- Slowest: `gcc-dg` 0.20 s (1886 cases, 43 MB), `builtin-consistency` 0.07 s
  (2 cases, 313 MB: it builds before it lists), `vlink-msvc-cmdline` 0.04 s.
- Largest: `vir-equiv` and `vir-equiv-a64` 5618 each, `cxx-prefix` 3121,
  `cxx-run` 3117, `x86-intrinsics` 2101, `cfi` 2267.
- 0 cases: `llvm-test-suite`, `cxx-spec`, `cxx-sema`, `cxx-mangle` (their
  inputs are under `work/`, absent here).  S1's "unexpectedly empty selection"
  rule would flag these.
- Times are below the clock's useful resolution for most suites; the S0
  no-op catalogue is needed to measure per-case cost.

## Per job (`ctest` selection by label, from `src/CMakePresets.json`)

Tests selected by each test preset in this configuration (the jobs of
`x86.yml` run `ctest --preset` for generic, x86, checks and passes, and
`cmake --workflow --preset` for asan and tsan; `arm64.yml`, `musl.yml`,
`macos.yml` and `msvc.yml` run workflows of the same name):
generic 96, x86 102, checks 36, passes 10, arm64 48, asan 8, tsan 3, musl 3,
macos 3, apple-clang 3, gcc 3, msvc 1.  Local presets: vcc 229 (everything but
the CI-only labels), windows 369, vtest 123, vir 85.

Coverage by those twelve CI presets: 248 tests run in exactly one, 16 in two,
12 in three, and **111 in none**: 58 labelled `fast vir`, 23 `fast vir vtest`,
18 `packages` (slow by design, `-L packages` by hand), 11 `fast`, 1 `speed
vtest`.  `nightly.yml` runs only `asm-random` with new seeds.  The `windows` test preset
(`windows.yml`, workflow `windows`, runner windows-2025) excludes only
asan|tsan|musl|macos|msvc, so by label it selects all 111.  But it is selected
by label, not known to run: on Windows `tests.cmake` registers a different set
(the tests are guarded per host, and the Linux-program suites skip), so the
count that really runs there is not known from this Linux configuration.  The
18 `packages` and the `speed` test are in the windows selection only because
the preset has no include filter.  Net: on the Linux jobs the 111 never run in
CI; whether any run on Windows needs a Windows configure (S0 follow-up).

Not recorded yet per job: timeouts, exclusive resources and expected failures
(only in the 387-test totals above), and the Windows/Wine and macOS runs, which
this host cannot configure.

## The no-op catalogue (`vtest suite noop`)

`src/bin/vtest/suite-noop.cpp`: 20000 cases `case-NNNNN`, each judged by a
function that returns at once; no compiler, linker or program.  `perf stat`
(`instructions:u`, `task-clock`), `taskset -c 2-7`, three runs each, same
build; instruction counts repeat to about 10 in 10^6, so noise is below any
budget one would set.  The usage-error path (`vtest collect nosuchsuite`) costs
0.99 M instructions, 0.42 ms: the start-up floor.

| Path | Instructions | Per case (floor removed) | task-clock |
|---|---|---|---|
| `collect noop` | 33.91 M | 1645 | 1.7-1.8 ms |
| `suite noop -j 1` | 31.83 M | 1542 | 1.7 ms |
| `suite noop -j 6` | 32.3-32.4 M | 1570 | 5.1-5.4 ms |

Reading: the suite builds the 20000 names (`text_format`) in both paths, and
that dominates; dispatch of a case that does nothing is below what this
measures, and `-j 6` costs 0.5 M extra instructions and three times the CPU
time for no work to share.  So these numbers are the floor for a collect or
run of 20000 cases in vtest as it is, not yet "dispatch of precollected cases"
(that needs the S2 collector) nor "dispatch with recording" (S1).  Heap calls
per case are not measured (no counter here); `bytes written`: none.

## Not yet done (S0 exit condition)

- Per job: timeouts, exclusive resources, dropped and expected-failure
  cases; whether the 111 unselected tests run anywhere.
- Cold collection, heap calls per case, artifact bytes; dispatch of
  precollected cases and with recording as those paths exist.

Reproduce the inventory: `cd src && cmake --preset vcc`, then
`ctest --show-only=json-v1` in `build/cmake/vcc`.

## Finding while wiring S1 (2026-12-18)

`vtest suite vcc -O 2 -j 8` fails one case on main as well (three runs on
`8ddb1bea7e`'s tree: `vcc/fp_compare_builtin [signal] signal 6`), `-j 16`
(what ctest passes here) fails `vcc/vir_x87_long_double [output]` (457 bytes,
expected 456), and `-j 6` and `-j 1` pass.  The failing case changes with the
shard layout, which points at state leaking between programs that share one
execution shard (x87 control word or similar): the "state leakage" scenario of
S1's acceptance catalogue.

Diagnosed and fixed the same day with the machine state S1 records: the new test `vcc/x87_start_state` (x87 control, status and tag words and MXCSR at start) failed inside a shard with status word 0x23 and MXCSR 0x1fa2 (sticky invalid-operation, denormal and precision flags left by the program before it), and passed alone.  The loader now runs `fninit` and `ldmxcsr 0x1f80` before each program; `vcc` passes at `-j` 1, 2, 6, 8 and 16.  The same test found that vcc assembled `fnstenv` as `fnsave` (arch/x64/as/sse.cpp chose the opcode by `mn[2]`), which wrote 108 bytes for 28 and smashed the test's stack.
