# SEP-3: test collection, fixtures and recorded runs in vtest

The design of `src/bin/vtest/`; its source cites the stages below.  vtest is the only runner: `vtest SUITE` runs a suite,
`vtest --tests` the list in `src/tests.cmake` and `src/ci-tests.cmake`.  CTest and the Python runners are gone, so
where a stage says CTest, read that list.

| Stage | State (2026-12-24) |
|---|---|
| S1: every selected case accounted for, failures archived | built |
| S2: collection, named runs, fixtures, pytest's command line | built; what is left is under "pytest parity" |
| S3: source directives, VIR comparisons, snapshots | first slice built |
| S4: one CPU budget over suites, levels per job | open |
| S5: coverage of the compiler | open, needs a proposal of its own |

## Implementation constraints and performance

Apply the repository's C++ rules to the runner, generator, generated code,
coverage runtime and reporters. No C++ standard library runtime dependency.
Only the header-only, non-allocating facilities allowed by
`vtest --check std-headers` may be used. No STL containers, owning strings,
streams, smart pointers, `std::function` or allocating algorithms. Use
`common/` regions, arrays, buffers and string indexes, and `port/` mappings,
processes, clocks and task scheduling. Check generated wrappers too.

* Scan metadata once from mapped files. Keep spans into stable input and
  intern repeated names. Filter suites and parameter domains before expanding
  products. Materialize only selected tuples and defer formatted IDs until
  display or serialization. Exact selection must avoid unrelated generators.
* Resolve fixture names and dependency order at build or collection time.
  Emit direct typed calls and compact indexed slots. No string lookup,
  per-dependency heap allocation or global lock in fixture dispatch. Reuse
  worker scratch regions and reset them at verified lifetime boundaries.
* Keep compilation and linking in process. Spend processes on isolation
  boundaries and batches. Keep I/O off compiler threads where possible.
  Publish compact worker events through bounded buffers with crash-safe
  per-thread case records. Format diffs, symbolize stacks and copy large
  artifacts only on failure or explicit request.
* Measure the cost of the passing path with recording and coverage enabled,
  then isolate each cost. Track instructions and heap calls per selected
  case, setup hits and misses, bytes written and scaling at one and six jobs.
  Include exact-ID selection from a large matrix and a no-op fixture chain.
  Verify zero incremental heap calls in warmed fixture dispatch. Compare
  identical matrices before claiming a speedup from framework changes.
  Investigate repeatable regressions before migrating the next family.

## S1 — Preserve the evidence

Adapt the existing build/run, snapshot and custom check paths before changing
their scheduling. S1 derives identity and configuration from the existing
suite, options, host and case names. It requires no S2 context or fixtures.

### Identity and outcomes

A case is a test with a resolved parameter tuple. Use a repository-relative
name, test function and ordered, escaped parameter names and values. Reject
duplicate IDs. Never derive names from discovery order, addresses or worker
numbers. Store the context, effective flags and build identity alongside
the ID so previous failures from incompatible runs cannot collide.

Record selection before dispatch. Publish a slot per executing thread with
case, stage and generation before entering a job. Propagate case identity
to nested tasks. Preserve committed outcomes on process death. Assign CRASH
only when fault attribution is reliable. Mark interrupted peers ERROR with
the same incident ID. If attribution is unknown, record the process crash
and mark all active cases ERROR. Redispatch untouched cases to a fresh
worker if the run continues. Never silently retry a started case.

A case may be idle between completed and pending stages. In `suite.cpp`
the whole build finishes before execution shards start. If another compile
crashes after A links, preserve A's successful link. Run its pending steps
if safe. If abandoned, mark A ERROR against the incident, with execution
unstarted. Apply the same rule to cancellation between pools. Reserve
NOT-RUN for cases with no started stage.

Enforce hard deadlines at a killable process boundary. Isolate a case up
front if its deadline must not interrupt peers. Never cancel a compiler
thread in place. Preserve the address reservation handler's first chance
to service a valid first-touch fault. Test both a successful mapping and
a real crash. Record sanitizer evidence when ASan handles the signal.
Use spawned children on hosts without fork.

A parent process journals starts and completions, including fixture setup
and teardown. Each selected case gets
exactly one terminal outcome. Keep the underlying stage and cause even
when an expectation changes the verdict.

| Outcome | Meaning |
|---|---|
| PASS | All required steps completed and matched |
| FAIL | An assertion or expected output differed |
| ERROR | Collection, fixture, runner or infrastructure failure |
| CRASH / TIMEOUT | Unexpected termination or elapsed deadline |
| XFAIL | A declared issue, condition, stage and failure kind matched |
| XPASS | The expected failure passed, which fails CI |
| SKIP | An explicit rule prevented execution, with a reason |
| UNSUPPORTED | A required capability is absent |
| NOT-RUN | Selected work never started, with a cause such as fail-fast or failed setup |

Count deselected cases separately. Report a failed shared fixture once and
link blocked cases to it. Unexpected crashes, timeouts and infrastructure
errors cannot satisfy an output XFAIL. An intentionally negative test
asserts its expected diagnostic or exit directly. Fail CI on unexplained
missing results, missing required capabilities or an unexpectedly empty
selection. Keep previous failures for cases a filtered run never judged.

Record setup, teardown and whole-suite assertions as separate results that
affect exit status, JUnit and the archive. For `vir-equiv`, merge witness
counts across complete shards separately for each required target and level
(O0, O1, O2). Never pool levels. Test all cases passing while one required
O1 pass has no witness. Report filtered corpus checks as omitted. A missing
required shard is an error. If a result cache supplies a pass, record its
origin and skipped stages. Never credit those stages with fresh coverage.

### Run archive

Use `build/test-results/<run-id>/`. Prune completed local runs by configurable
age and size, preserving active and pinned runs. Generate a GitHub job
summary and source annotations from the same sanitized events as the archive.

#### One metadata format

Use one versioned UTF-8 JSON Lines stream, `run.jsonl`, as the authoritative
metadata for a run. One complete JSON object per line lets the reader recover
completed records after a crash without rewriting a growing JSON document.
The supervisor serializes compact worker events in batches. Workers do not
construct JSON on the compilation path.

```jsonl
{"seq":0,"kind":"run","version":1,"id":"r17","context":"native","seed":42}
{"seq":1,"kind":"case","id":"vir/edit::inline","owner":"src/vir","params":{}}
{"seq":2,"kind":"start","id":"vir/edit::inline","worker":2,"stage":"verify"}
{"seq":3,"kind":"result","id":"vir/edit::inline","outcome":"FAIL","elapsed_ns":74000}
{"seq":4,"kind":"end","complete":true}
```

The example shows one failed assertion in a completely recorded run.
Completeness and success are independent. Require a versioned header,
contiguous sequence numbers starting at zero and stable references. Reject
unknown major versions. Ignore additive fields. Commit a successful end of
recording only after teardown and suite assertions. A missing or incomplete
end, truncated line, sequence gap or interior corruption makes the run
incomplete. Preserve trustworthy results, report the offending offset and
emit a run-level infrastructure error in JUnit and a failing CI status,
even if every case passed. Test both removing the final record after all
passes and deleting a complete interior record while retaining the end.
Retain per-thread crash slots until the supervisor has committed their state.

Build references, collection decisions, parameters, fixture dependencies,
steps, worker order, results, replay inputs, coverage and attachments use
the same stream. Store shared metadata once and refer to it by ID. Keep
large or binary payloads as separate files referenced by relative path,
size, media type and digest. Reject paths escaping the archive. Record an
omission reason for withheld bytes. No per-case metadata sidecars.

Use the same record definitions for `--collect --jsonl`, live reporting and
offline inspection. JUnit XML, Cobertura XML, CI annotations, timing indexes and last-failure
selection are derived views. Test that deleting all derived files leaves
inspection and rerun selection unchanged. This is the interchange format.
C++ collectors and inline expectations remain the authoring interface.

#### Evidence and retention

* **Once per build**, publish exact tools, matching debug symbols, runtime
  objects, build IDs, revision and CI image identity. Keep them at least as
  long as the referencing runs. Verify IDs before opening a debugger.
* **Once per run**, save the resolved plan, host capabilities, working
  directories, argument vectors, allowlisted environment, order seed,
  generator seeds, worker journals, stage timings and coverage completeness.
* **Per failure**, retain the input or generated reproducer, required local
  dependencies, expected and actual bytes, diff, stdout, stderr and relevant
  VIR, assembly, object and executable when produced. Keep the original
  signal or exception, faulting thread, stack addresses and module mappings,
  symbolized frames where available, sanitizer output and last known pass.
  A separate supervisor can symbolize after a crash. Record unavailable
  evidence explicitly. Restrict dumps that could contain secrets.

Set a recording policy per input before collecting evidence. For restricted
inputs such as `work/spec`, save the source pin, digest, relative path and
generator arguments. Omit restricted bytes from every output, including
derived diffs, diagnostics, attachments, dumps and CI annotations. List
omissions in `show`. Test with a sentinel string in a restricted fixture
and scan the complete upload for leaks.

Start on Linux with raw fault information, build IDs and matching images.
Keep the linked file before cleanup or save pre-relocation bytes for a
memory-only image. Prefer native offline symbolization from the matching
image and debug data. Where unwinding is unavailable, preserve the fault
address and module offsets when available and record the missing stack.
For existing Wine jobs distinguish launcher failures from observed program
failures. A missing guest stack does not block the native milestone.

Use a final CI upload step even after test failures. Do not copy a worker's
whole environment or duplicate build trees per case. Cap optional large
files and report truncation. Preserve the first failure if a diagnostic
rerun produces richer output or passes. A recorded worker sequence helps
reproduce state leaks but cannot reconstruct an arbitrary thread interleaving.

```text
vtest --show <archive>                       inspect without executing code
vtest --show <archive> --failed
vtest --rerun <archive> --case <id>          execute the recorded configuration
vtest --show <archive> --case <id>           print debugger command and symbol paths
```

For a single-case rerun reserve exit 0 for success, 1 for the recorded
failure reproduced at the same stage with the same cause, and 2 for a
different failure or an inconclusive rerun. Record the observed disposition
even on mismatch. Keep existing `--replay FILE` for executing an ordered
worker journal.
Print the exact quoted rerun command and archive path with each failure.
Test the archive reader on a clean machine without a checkout, with a missing
symbol bundle, a mismatched build ID and a truncated journal.

Record logical roots for the checkout, build, sysroot and resource headers.
Rebind working directories, argv paths and both host discovery and driver
search paths. `VTEST_ROOT` alone cannot override the embedded `VCC_INCDIR`.
Record the CI container digest and print a pinned container command where
available. Unpack under a different absolute path with the original checkout
absent. Reproduce a failure that includes a vcc header and verify its digest.
Refuse exact reruns when required inputs are absent or differ. Inspection
must remain available without executing archive contents.

### CI integration and XML exports

Provide two native exporters. JUnit XML ships with S1. Cobertura XML ships
with the first vcc coverage data in S5, before enforcing a coverage gate.
Both consume the recorded run and its referenced payloads, without invoking
a compiler or external converter. For example, after a validation job,

```sh
vtest --report build/test-results/pr-x64 --junit-xml junit.xml
vtest --report build/test-results/pr-x64 --cobertura-xml cobertura.xml
```

* **JUnit XML** emits a suite per component and configuration, with stable
  parameterized case names, source locations and elapsed seconds. Map FAIL
  and XPASS to failures, CRASH, TIMEOUT and ERROR to errors, and XFAIL,
  SKIP, UNSUPPORTED and NOT-RUN to skipped entries with the original
  disposition and reason. Include failed fixture and corpus assertions
  once. A missing required result gets an infrastructure error so an
  interrupted run cannot look green. Include bounded, sanitized diagnostics
  and archive references.
* **Cobertura XML** maps components to packages and repository-relative
  source files to classes. Emit executable lines, including zero-hit lines,
  using the vcc map. For bitmap data use 0 or 1 hits. Merge compatible
  shards by file and line before computing totals. Report branch coverage
  only where measured. Never substitute VIR pass counts or treat an
  uninstrumented component as fully covered.

Run export and upload steps even on test failure. Give each job and shard
a distinct artifact name and publish both XML files for instrumented jobs.
Publish JUnit alone for jobs without coverage. A required coverage job with
missing or incompatible data reports an error and withholds the authoritative
Cobertura report. Retain the partial run for inspection. Keep test failures
visible if an exporter also fails. CI summaries link to the reports and
the underlying archive. Test XML escaping, duplicate shard input, empty
selections and crashed workers. Parse both reports in acceptance tests and
compare totals against known outcomes and executable lines.

### S1 acceptance

Extend `vtest-self` through its existing CTest entry with a permanent child
catalogue under `src/test/vtest-outcomes/`. Reuse `src/test/vtest/{bad,segv,hang}.c`
for compile failure, program crash and timeout. Give every outcome a case.
Include state leakage, two failures released from a barrier, wrong output,
wrong-stage XFAIL, XPASS, blocked setup, fail-fast and corrupt archives.
Add real fixture setup and teardown failures as S2 lands.

Kill a worker with two cases held at a barrier, one faulting. Include a
queued case, a committed result and, on the build path, a linked case
awaiting execution. Test both continuation and abandonment. Independently
author each scenario's expected table. Check child exit status, exactly
one outcome per selected ID, incident links, JUnit counts and offline
`show` against it. Reporter agreement alone can mask a shared bug.

In CI run the deterministic catalogue uncached with fail-fast off at
`-j 1` and `-j 6` under two fixed order seeds. Compare sorted case IDs,
resolved parameters, outcomes, stages, causes, expected and actual content
digests, suite assertions and exit status. Ignore worker IDs, arrival
order, run-local paths and elapsed time. Check intentionally order-sensitive
scenarios, fail-fast and worker death separately against their invariants.
The set already started may differ.

Require the no-op comparison against S0 and an offline diagnosis and
relocated rerun of one deliberately failing Linux CI job before moving on.

## S2 — Collection, named runs and fixtures

### S2 status (2026-12-18)

The command line is pytest's, with no subcommands (`src/bin/vtest/cli.cpp`): `vtest [OPTIONS] [SUITE[::TEXT]...]`
(no SUITE: every suite; a directory of the checkout selects the suites whose `covers` names it or a parent or child,
`vtest src/frontend/cplusplus/sema`; `SUITE::ID` is a pytest node id: that case and its `[parameter]` rows (`--node ID`, exact, not a substring), `PATH` under `src/test` selects the cases of its files (`PATH::ID` one of them), `-k` is the expression; `--collect-only`/`--co`, `--lf`, `-n N`; with `-k`, a suite
with no matching case is deselected, not skipped); the tools are options (`--check NAME`, `--gen NAME`,
`--snapshot NAME`, `--msvc-run MODE`, `--show/--rerun/--report ID`, `--prune`, `--run NAME`, `--list-runs`); an old
subcommand is an error that names its replacement; fixtures (`fixture.h`: `c.fixtures().add<T, setup, teardown>("name", FixtureSuite|FixtureCase, {needs})`, `test.uses({ref})`, `instance.get(ref)`; slots in setup order, typed, no lookup by name; suite scope set up once by the supervising process for the selected cases that need it and inherited by forked workers, case scope per case with teardown in reverse even after a failure; a failed setup is printed once and its cases are ERROR; a test with no parameters is one case; `interrupt`, `x86-leaf-frame` and `opt-debug` are on them; every check suite and the probes are collector tests (`collector_run`), most with a suite `workspace` fixture in place of a global context; `noop` is one test with a 20000-value axis, `check-accounting` runs its scenarios through the collector (they exercise `check_run`), and the build-and-run suites declare their cases as recipe tests of a `Collector`. Recipe tests (`Test::source/expectation/probe/xfail/...`, `{axis}` in a probe argument, `collector_cases`) replace a hook by declarations: `ldconst`, `bflayout`, `vas-obj`, `cxx-include-guard`, `gcc`, `inline`, `alias` and `tcc`, `cfi`, `cxx-depfile` and `c2y-cache` (three axes), `dwarf`, `probe-fault`, `vlink-bad`, `atomic`, `pic`, `cxx-unsupported`, `embed-search`, `vcc`, `gcc-execute`, `gcc-dg`, `bitint`, `abi`, `cxx-prefix`, `diag`, `onboarding`, `vlink-pe-bad`, `vlink-opts`, `debug-coverage`, `debug-info`, `debug-values`, `asm-random` and `cxx-debug-lines` are ported (`Test::native`, `settings_from_source`, `Collector::skip_table`); none are left. (A `workspace` and the entry `stub`, compiled once instead of per case, in a child process: workers forked from a process that has run the compiler crashed); fixture-dependent axes, `//% fixture` and cross-process records are not built); registered options (`option.h`: key, type or choices, bounds, default, `vtest --help` lists them) are set by `--set KEY=VALUE`, refused when unknown or out of range `--verify-each` is CI's checks policy (`-fvir-verify -fvir-check`) for one selection and `vtest --run verify` the code generators at -O3 under it (`//% require verify-each` is not built); (`report.tail-lines` is the first; `//% option` is not built); the processes vtest starts itself are reached by `--internal WORD`.

Built: `--program auto|inprocess|process` (the program stage of "Per-case options and process
boundaries"; `--compiler` and `//% require` are not built).  `process` links every image for the
system's loader (the dynamic linker and the C runtime's start files, as arm64 always does) and
launches it through the OS; `inprocess` runs it in a shard of this tool's loader and refuses, with
the reason, a program that needs a process of its own (thread-local storage), never falling back;
`auto` is today's choice.  The run header records the requested mode and each result the actual one
(`"program":"inprocess|process"`); `s1-acceptance` program-modes checks the three modes, the
machine state only the loader's run keeps, the refusal and a bad mode.  `vcc`, `cxx-run`, `gcc` and
`atomic` pass in both modes.  A refused forced-inprocess case is a FAIL at stage `load` for now, not
UNSUPPORTED.  Named runs: `vtest --run NAME [-j N] [-O L] [--record DIR] [--explain]`, `vtest --list-runs [--all]` (`named-run.h`, runs in `run-definitions.cpp`: `cache-replay`, `cxx-run`, `vcc`; `probe-env-ab/ba` are test children).  A run is a list of steps, one `vtest suite` process each; a step starts from the parent's environment minus the managed names (`VCC_DR`, `VCC_DR_GAIN`, `VCC_VMREG_CHECK`, even when set to 0) plus its own values; archives go to `DIR/NN-STEP/`.  `s1-acceptance` named-runs checks a contaminated parent in both orders, `--explain`, `--list-runs`, an unknown run.  CTest's `c2y-cache-replay` is now `vtest --run cache-replay`; the other `ENVIRONMENT` property (cxx-run-O0's `VCC_VMREG_CHECK`) and the CI jobs are not migrated yet.  Terminal output: `--progress=dots` (one symbol per outcome, a failure ends the line and its block follows) and `-v` (one line per case with outcome, id, duration and reason), through `run_record_result` so that every suite path reports; `--progress=dots` is the default (`.` pass, `F` fail, `s` skip, `u` unsupported, `x` xfail, `X` xpass, `E` error, `C` crash, `T` timeout), `-v` one line per case over it, `--progress=none` the old output, `live` is refused as not built, `--summary` and the errors-only default are not built (the existing summary lines are what other tests read).  `s1-acceptance` progress checks both and that the archives agree.  `--compiler auto|inprocess|process`: `process` builds each case in a `vtest build` process of its own (a manifest and results file each, merged into `build.tsv` in order, the shared runtime object private to the process; 558 `vcc` cases 4.7 s against 3.1 s) and gives each case of a check suite a forked worker (the `probe-leak` state leak goes); the header records the request.  `s1-acceptance` also covers vtest's selection (`-k` OR, `collect` counts), `--failed` and `--order seed:N`, so that each flag has a test of its own.  Per-case requirement: `/* vcc-require: program=process */` in a test of a `vcc`-style suite links the case for the system's loader and runs it in a process of its own under `--program auto`; a forced `--program inprocess` reports UNSUPPORTED with the reason (the outcome label of the `unsupported` stage); any other requirement ends collection with exit 2.  `s1-acceptance` require-process covers both.  Collectors for check suites (`collector.h`): `Collector::test(name)` with `parametrize(axis, values)` (independent axes: a product, last axis fastest), `row(name, bindings)` (correlated values), `exclude(bindings, why)` (dropped with the reason); case ids are `test[axis=value,...]` or `test[row]`; the judge gets an `Instance` and reads `value(axis)`; an unbound, repeated or undeclared axis ends collection with exit 2; `vtest SUITE --collect-only` prints each test's expansion (`2 x 2 + 1 row = 5 cases, 1 exclusion`).  A check judge returns `unsupported("reason")` to report UNSUPPORTED.  Pilots: the probe-params suite and `interrupt` (24 cases, ids like `return[level=O1,state=gregs,mode=s]`; the judge reads axes instead of parsing its own name); no other suite is migrated and the `//% parametrize` source directive is not built.  Not built: fixtures, options and `--set`, `--compiler`, per-case
requirements, `--explain`, the selection and terminal sections.

One invocation chooses one named run and resolves one immutable context.
It describes the host, execution runtime, defaults, capabilities, seed and
resource budget. Native and Wine runs are separate invocations. A compile-only
test may still vary the target. Process-wide options take effect before
worker initialization. Never mutate the process environment between threads.

CI launches separate named invocations for incompatible contexts. Within
one run partition work by process settings before spawning workers. Preserve
`VCC_VMREG_CHECK=1` for the existing non-MSVC O0 cxx-run jobs in a separate
pool. Explicitly unset inherited presence switches in ordinary workers.
`VCC_DR=0` still enables replay. Test both launch orders with a contaminated
parent environment.

A suite may define its run, collection hook, fixtures and tests in one C++
file. Shared runs such as `pr` and `full` live in a common translation unit.
The following sketches show the intended interface.

```cpp
void cache_replay(RunBuilder &run)
{
    run.select_suite("c2y-cache");
    run.environment("VCC_DR", "1");
    run.environment("VCC_DR_GAIN", "0");
}
VTEST_RUN("cache-replay", cache_replay);

VTEST_COLLECT
void collect(Collector &c)
{
    auto &test = c.test("standard-transition");
    test.parametrize("kind", {"complex", "range"});
    test.parametrize("target", {"x64", "a64"});
    test.parametrize("first", {"c23", "c2y"});
}
```

Here eight cases run in each of two invocations, ordinary and replay.
Each case keeps its twelve compilations in order in the same process.
Splitting these steps into independent cases would destroy the cache
transition under test. Report the failing step within its parent case.

Collection hooks may enumerate sorted files, read directives, derive rows
from registries and attach requirements. A final hook may annotate or filter
using collected metadata. Listing never starts a compiler, prepares a runtime
or writes generated programs. For `asm-random`, collect seed and language,
then generate the source lazily for selected cases.

Independent axes form a product. Explicit rows bind correlated values together.
Each row can have a stable name, requirements and a scoped expected failure.
Expand a shared fixture axis once, even through multiple dependencies. Apply
run defaults only to declared axes. Preserve explicitly required regression
rows in CI. User filters narrow the resulting set. Diagnose conflicting
bindings and explain excluded rows. Show expansion counts before execution.

### Per-case options and process boundaries

Borrow [pytest's markers for fixture data](https://docs.pytest.org/en/stable/how-to/fixtures.html#using-markers-to-pass-data-to-fixtures)
and [registered command-line options](https://docs.pytest.org/en/stable/example/simple.html#pass-different-values-to-a-test-function-depending-on-command-line-options).
A collector registers each option's name, type, choices, default and scope.
Tests supply values as metadata, including on individual parameter rows.
Validate before dispatch. Fixtures receive resolved, read-only values.
Options affecting fixture output participate in its cache key. Keep compiler
arguments, runner options and program arguments separate. A test cannot
inject arbitrary runner arguments, change the CPU budget or enable blessing.

For suite-specific settings, register a namespaced key in C++ before
collection. For example, a sema collector could declare a bounded integer
`cxx-sema.max-diffs` for the diagnostic display limit. Accept
`//% option cxx-sema.max-diffs=3` on a local input or set the value in
the collector for a vendored case. Expose `--set cxx-sema.max-diffs=3`
and list registered keys in help. This limit affects presentation only.
Always evaluate every claim. Reject unknown keys and out-of-range values.

Two independent choices matter for C++ regressions. In-process always means
inside a reusable worker, never the supervising process.

| Option | `inprocess` | `process` |
|---|---|---|
| `--compiler` | Call the driver library in a reusable worker | Start a fresh compiler worker for the case |
| `--program` | Load the linked image in a reusable native execution shard | Launch the executable via the OS in a fresh process |

Both default to `auto`. Prefer reuse where supported. Preserve required
isolation and native loader constraints. A fresh compiler worker still uses
the driver library so a multi-step case can share state internally. Tests
of the actual `v++` command line explicitly use a driver process fixture.
A fork of an already warmed compiler does not guarantee clean initial state.

```sh
vtest cxx-sema --compiler=process
vtest cxx-run --compiler=inprocess --program=process
vtest cxx-run --compiler=process --program=process
```

For example, a program that changes process-wide state can require its own
executable process while retaining fast compilation.

```cpp
//% test run
//% flags -std=c++20
//% require program=process
```

A C++ collector can express the same requirement or supply a soft default.

```cpp
test.require(options.program, Mode::Process);
test.set_default(options.compiler, Mode::InProcess);
```

Resolve defaults from suite to run to case or parameter row, then apply
explicit CLI choices. Treat requirements as constraints throughout. Reject
a conflicting explicit choice with the case ID and reason. If the host
cannot satisfy a required mode, report UNSUPPORTED under the usual CI
rules. Reject a program option on a purely compile-only selection.
`--explain` and `run.jsonl` show requested and actual modes, their origins
and any automatic fallback. A forced in-process run must never silently
fall back to OS execution. Keep legacy `--isolate` behavior on old commands
during migration and document the corresponding stage-specific choices.

Today `cxx-sema` uses `compile_capture` and normally runs in forked check
workers on POSIX. It has no program stage. Preserve its recorded oracle,
diagnostic comparison and suite-wide checks in both compiler modes. For
`cxx-run`, preserve flags, multi-unit linking, O0 symbol checks, stdin,
arguments, output and exit checks across both program modes. Return fixture
results across process boundaries as records or artifacts, never pointers.

Resolve the loader after inspecting objects and before linking. On Linux
the OS loader path needs a dynamic linker and startup objects. Include
resolved mode, runtime and link inputs in link and result cache keys.
If automatic fallback changes the required image, relink for that loader.
With one eligible source and a warm link cache, alternate program modes
in both orders. Bypass result reuse. Assert actual launch path and recorded
link inputs as well as output and exit status.

Test a state leak with two ordered cases, verify fresh execution removes
it, and check worker reuse by counting launches. Compare all four supported
`cxx-run` combinations on a small corpus and both `cxx-sema` modes on the
same recorded inputs. Include a loader-ineligible program and an explicit
mode conflict. Run this focused parity check outside the default matrix.

### Optional validation between VIR passes

Expose the existing CI `checks` policy through the same option mechanism.
Keep ordinary runs fast. The `verify` named run requests extra validation
for its codegen suites. A developer can request it for a single selection,
and a regression can require it even during an ordinary run.

```sh
vtest --run verify
vtest cxx-run -k overflow --verify-each
```

```cpp
//% test run
//% require verify-each
```

Use the compiler's existing `-fvir-verify` and `-fvir-passes=verify`.
Check each executed VIR row after it runs, even if it reports no change,
and check preserved analyses. Keep the existing allocation checker policy
(`-fvir-check` is already on by default). Never insert, repeat or reorder
optimization passes. Compose verification with the case's existing pass
selection in one effective `-fvir-passes=` value. For example,
`-fvir-passes=-unroll` becomes `-fvir-passes=-unroll,verify`. Appending
a second flag would overwrite the first in the current driver.

Apply this option only to jobs that build VIR. Explain exclusions in mixed
runs and diagnose an explicit request matching only semantic checks.
Include the policy in compilation cache keys and rerun records. A cached
ordinary build cannot satisfy a verification request. On failure report
the function, pass, verifier diagnostic and available failing VIR, even if
the compiler subsequently falls back.

For acceptance compare executed row order with and without verification
on a fixed input with one pass disabled. Check that the disabled row stays
absent, that the first invalid intermediate is attributed to its producer,
and that ordinary runs incur no additional verifier calls. Measure the
extra cost separately from the default run.

### Tests beside the implementation

Use the smallest directory that owns the behavior. For example,

```text
src/frontend/cplusplus/sema/tests/    semantic queries and analysis
src/frontend/cplusplus/lexer/tests/   C++ lexical rules
src/frontend/lex/tests/               shared lexer
src/vir/tests/                        VIR builder and editing
src/vir/pass/tests/                   transformations shared across passes
src/codegen/gen/tests/                function builder
src/bin/vtest/tests/                  runner behavior
```

Keep a test's inputs, expected output and supporting files together.
Build test-only C++ sources into test targets, outside production unity
lists and release binaries. Distinguish compiled test registrations from
compiler inputs explicitly. Never compile every `.cpp` fixture into vtest.
Keep shared integration suites, third-party corpora and cross-component
programs in `src/test/`. Register component ownership for relevant shared
cases without copying their inputs or running them twice.

```text
vtest src/frontend/cplusplus/sema
vtest src/frontend/cplusplus/lexer/tests
vtest src/frontend/lex src/vir --collect
vtest src/vir/pass --select 'simplify and not slow'
```

An implementation directory selects its subtree by owner, including shared
cases assigned there. A literal `tests/` path selects files under that path.
Match path components, union multiple selectors by stable case ID, then
intersect with filters and run requirements. Resolve paths from the working
directory and normalize to repository-relative paths. Index suite roots so
a lexer-only invocation can skip unrelated collectors. Fail an explicit
empty selection with a diagnostic. Check that selecting sema excludes
lexer-only cases and that selecting both includes a shared case once.

### Replace self-test modes with ordinary cases

Extract the assertions behind `virtest --selftest` into VIR builder, edit
and codegen tests. Split `-fcxx-dump=selftest` between parser and semantic
analysis tests. Move `vtest check ... --selftest` and generator tests next
to their implementations. Give each independent behavior a name, individual
failure evidence and a direct selector. Keep stateful sequences together.
For runner behavior, launch an isolated child on a tiny explicit fixture
catalogue and assert on its exit and records. Never recursively run the
parent suite. Retain cheap production invariant checks in the compiler.

Inventory old assertions, run both paths and compare failures on deliberately
broken fixtures. Preserve host coverage and update CI and documentation
before deleting the old command modes. A case that just invokes an aggregate
self-test is a temporary migration adapter.

### Dependency injection

```cpp
void register_equivalence(Suite &s)
{
    auto source = s.input<Source>("source");
    auto pass = s.input<Pass>("pass");
    auto before = s.fixture("before", compile_vir, source);
    auto after = s.fixture("after", clone_and_apply, before, pass);
    s.test("equivalent", check_equivalent, before, after);
}
```

Pilot explicit typed C++ registration. Handles distinguish two fixtures of
the same type. The runner injects their values into ordinary functions and
the host compiler checks argument types. `clone_and_apply` takes the original
by const reference. Resolve names once and diagnose duplicate IDs, missing
dependencies, cycles and invalid lifetimes before dispatch.

Measure registration boilerplate and build cost on the three pilot suites.
Only pursue signature-based generation if it materially reduces that cost.
A generator would need portable declaration rules, dependency tracking and
fresh output before linting on every supported host. Avoid a C++ parser in
the initial build.

Construct fixtures lazily and tear them down in reverse dependency order.
Start with case and worker scopes. Introduce session, suite or source
scope only if a pilot demonstrates measured reuse and safe ownership.
Compare registration code, diagnostics and cost with the original loops.
Keep plain collectors where fixtures add no value. A long-lived fixture
cannot retain a shorter-lived dependency. Include all transitive parameter
values affecting
the fixture in its key. A worker-local instance stays with its worker.

Use RAII on normal paths. A supervisor owns temporary directories and child
processes across crashes. Discard poisoned workers and their mutable fixtures
after abnormal unwinding. Test teardown failures and setup that fails halfway.

### Selection and presentation

```text
vtest --run pr -j 6
vtest --run verify --collect --group-by pass
vtest --run full --select 'overflow and not vector' --param opt=2
vtest --run cache-replay --explain <id>
vtest --fixtures-per-test <id>
vtest --setup-plan <id>
vtest --failed --durations 20
vtest --order random --seed 317456891
```

`-k` is pytest's: one expression of `and`, `or`, `not` and parentheses whose
words are case-insensitive substrings of the case id (`-k 'overflow and not vector'`);
a second `-k` is refused (`-k 'a or b'`).
A plain word is the old literal filter. Map old IDs to new ones during migration,
including skip and XFAIL tables, expectation paths and saved failures.
Reject ambiguous mappings. Prefer flags and typed parameters over new
environment switches. Migrate existing seed and count switches with aliases.

List suites, markers, fixtures and named runs from the registry. Explain
effective flags, fixture dependencies, parameter origins and selection reasons.
Update `src/test/README.md` and generate option and directive reference text
from the implementations. Keep exact case IDs usable without expression parsing.

### pytest parity (2026-12-19)

The command line is meant to behave as pytest's.  Done: no subcommands, `PATH`, `PATH::ID`, `SUITE::ID` (exact, with
`[rows]`), `-k` and `-m` expressions (`and`, `or`, `not`, parentheses; `-m` words are `//% tags`, exact), `-x`,
`--maxfail N`, `--durations N`, `-r f|s|p|a|A` (the short summary of one suite), `-s` (accepted; a native suite still captures the program's output for judging, so it changes nothing there), `--lf`, `--co`, `-v`, `-q`, `-n`; exit codes 0 passed, 1 failed, 2 interrupted or a collection error,
4 usage, 5 no tests collected; UNSUPPORTED is a skip (counted as skipped, not failed, and not toward `-x`).
Options are one table (`option_table()` in `cli.cpp`, `common/cmdlib.h`'s `CmdlibOption`): parsing, which words take a value, `--help`'s list and `--name=VALUE` come from it; an unknown option or a missing value is exit 4.
Left, in this order: UNSUPPORTED as a skip on the native path (`--program inprocess` still counts it failed; JUnit too); `-r` and `--durations` for native and snapshot suites (only check-run suites honour them today); `--capture`; `-r` for the all-suite run; the `=== N failed, M passed in Xs ===`
banner per run (the per-suite lines are still `NAME: N passed, ...`); `--co` as pytest's tree and count line; `--setup-plan`,
`--fixtures`; `--tb`; `-p`/plugins and `conftest` have no counterpart (fixtures are typed C++).

### Terminal output

Keep [pytest's compact progress and verbosity](https://docs.pytest.org/en/stable/how-to/output.html)
and borrow [Jest's](https://jestjs.io/docs/cli) emphasis on suites for large
interactive runs. Verbosity controls what stays in the log. Progress controls
what the user sees while waiting. Neither changes capture, scheduling or
the result archive.

| Invocation | Output |
|---|---|
| `vtest` | Errors only. A successful run writes nothing. |
| `vtest --summary` | Errors plus final counts, elapsed time and seed |
| `vtest --progress=dots` | One character per completed case, then a summary |
| `vtest --progress=live` | Compact suite and worker status, then a summary |
| `vtest -v` | One persistent line per case with outcome, full ID, duration and any skip or XFAIL reason, then a summary |
| `vtest -vv` | Also show resolved options, fixture and stage timings, commands and expanded failure context |

For example, the live display for a run with six workers could read

```text
 PASS  frontend/lex                  184 passed           0.3s
 FAIL  vir/pass                      310 passed  1 failed 0.8s
 RUN   cxx-run                       712 / 1200           2.4s
 RUN   cxx-sema                      516 / 1480           2.1s
       1723 / 3175 cases    6 workers    1 failed         2.6s
```

Dots use `.` for PASS, `s` for SKIP, `u` for UNSUPPORTED, `x` for XFAIL,
`X` for XPASS, `F` for FAIL, `E` for ERROR, `C` for CRASH, `T` for TIMEOUT
and `-` for NOT-RUN. Wrap at terminal width. Print a failure immediately
as one uninterrupted block, including its case ID, diagnostic or focused
diff, archive path and rerun command even at default verbosity. Resume
progress below it. A summary must not repeat the diagnostics.

Use a single reporter on the supervisor. Batch dots and refresh live rows
at most ten times per second. Keep worker output captured. On a pipe or
in CI, degrade requested live output to one plain line per completed suite
and a summary. Use `--color=auto|always|never`. Reserve stdout for requested
machine-readable output and send human progress to stderr. Keep legacy
`-q` behavior on old commands. No full-screen TUI is needed for this step.

Test silent success, prompt failures during parallel runs, narrow terminals,
redirected output without cursor escapes and valid JSONL with progress on.
Check reporter totals against the archive and measure the passing path
with progress off and on.

## S3 — Test inputs and comparisons

### S3 status (2026-12-18)

First slice built: `src/bin/vtest/directive.h` is the typed parser of `//%` (and a one-line slash-star `%` comment, and `;%` in
a `.vir` file): `test`, `tags`, `parametrize` with `//%   v1 v2` rows, `requires` (`os`, `arch`, `abi`, `opt`), `flags` (split into
tokens before `${a}` is replaced) and `xfail bug=ID [when=opt:L|os:N|arch:N] [stage=] [kind=]`.  Unknown keys, a repeated `test` or
`parametrize`, a row of the wrong width, an unbound `${name}`, an orphan continuation and a malformed `xfail` are errors
`FILE:LINE: message`.  The `directives` suite (`src/test/directives`, `--bless` rewrites the `.expect` files) checks what each
file declares and each error.  The `vcc` suite reads the directives of its sources (`src/test/vcc/directive_rows.c`: a case per
row, `requires` drops, `xfail when=` applies at the whole case); `cxx-run` reads them too, with a `units` key for the extra sources (`src/test/cxx/run/directive-rows.cpp`; its `cxx-run-*` comments still work, and the 3152 cases at -O0 are the same plus the two rows), `diag` reads `flags`, `requires`, `xfail` and the tags `formats` and `fix` (`src/test/diag/directive_flags.c`); `abi` reads `flags`, `requires` and `xfail` of the caller and `flags` of the callee (`src/test/abi/directive_flags`).  `gcc-dg` needs no `//%` reader: GCC's own `dg-*` comments are an upstream dialect, kept unchanged and read by the adapter `gcc-directives.cpp`, as this section requires.  414 `cxx-run` programs carry `//% flags` in place of `cxx-run-flags`/`cxx-run-vflags` (the same line, so no line number moves; `run_flag_words` is the one reader for `cxx-run`, `cxx-prefix`, `vir-equiv` and `msvc-run`; case counts are unchanged); `cxx-run-xfail`, `-requires` and `-units` are not converted.  166 `diag` files carry `//% flags` and the tags `fix` and `formats` in place of `diag-flags`, `diag-vxx-flags`, `diag-fix` and `diag-formats`; their `.stderr` snapshots are unchanged, four JSON/fixed snapshots moved only by the shorter comment's byte offsets (blessed); `diag-mode`, `diag-xfail` and `diag-differs` are not converted.

VIR: `src/bin/vtest/vir-diff.h` is the codec of the complete diff form (`-` input only, `+` expected only, any other line both): `vir_diff_make` from the legacy input, `; ---`, expected output, and `vir_diff_project`, the one reader.  The `vir-diff` suite converts every fixture of `src/test/vir/pass` and projects it back byte for byte, checks the diff is smaller than the two texts and that a leading marker in a legacy line is refused.  Not built: the `; PASSES`/`; CHANGES`/`; EXPECT-REPORT` header, comparison under renaming, partial `MATCH` patterns, `vtest --review`, and `vir-mutate`'s use of the reader.  virtest and the `vir` suite read a fixture whose first line is `; FORMAT: diff` (`include/vir/diff-form.h` expands it to the legacy text; `--bless` refuses it: edit the `+` lines); 307 of the 311 fixtures are in that form (6462 lines added, 9982 removed); the legacy form stays for the `DOM` fixture (byte-exact until ordered dominator expectations) and three whose diff is no smaller.  `vir-mutate` expands before it cuts the expectation, so its seeds are the same bytes as before.  Not built: `stage=` and `kind=` precision of an xfail (parsed and
validated, the case still xfails as a whole), `${...}` in `requires`, quoted tokens, inline diagnostic ids, `tags` selection, the
other suites' dialects (`cxx-run-*`, `diag-*`, `dg-*`, `abi`), the adapters for upstream corpora, and the VIR pass format.

### C and C++

Use one typed directive parser. Support `//%` and `/*% ... */` for C and
C++ (the latter works under strict C90), `;%` for VIR and the target's
comment syntax for assembly. Keep line-sensitive tests stable with sidecars
or trailing directives. Compare diagnostic locations and debug marks during
migration. Borrow capability predicates from [lit](https://llvm.org/docs/CommandGuide/lit.html).
Source
files declare their contract. Suite collectors supply defaults and named
runs choose the configurations to exercise. For example, on LP64 targets

```c
//% test compile
//% tags layout regression
//% parametrize (type, size)
//%   char 1
//%   int  4
//%   long 8
//% requires abi=lp64
//% flags -DTYPE=${type} -DSIZE=${size}

_Static_assert(sizeof(TYPE) == SIZE, "size");
```

Specify argv token boundaries before substitution. Never evaluate shell text.
Support inline diagnostic IDs at source locations, expected status and short
output, adjacent files for longer output, and function-scoped VIR and assembly
checks. For example, `//% xfail bug=T-1842 when=opt:2 stage=execute kind=output`
applies only to that mismatch. Unknown keys, conflicting scalar values and
unbound parameters are collection errors with file and line. Keep upstream
corpora unchanged through adapters. Parse legacy comments into the same model
and compare collected cases before removing each dialect.

### VIR transformations

At the baseline, 311 files live under `src/test/vir/pass/` and 186 contain
explicit `EQUIV` inputs. Preserve these inputs, verification and change
assertions. Adapted from `simplify/change-add-chain-wrap-unsigned.vir`,
the proposed complete diff spells common lines once.

```diff
; PASSES: canon,simplify
; CHANGES: yes
; EXPECT-REPORT: pass simplify @f: changed, 2 instructions
vir 1
target x86_64-linux
sig %s = (int) -> int
func @f %s {
b0:
  v0:i64 = param 0.0
  v1:i32 = trunc v0
-  v2:i32 = add v1, -16 nsw nuw
-  v3:i32 = add v2, 32 nsw nuw
-  v4:i64 = ext.4s v3
-  ret v4
+  v2:i32 = add v1, 16 nsw
+  v3:i64 = ext.4s v2
+  ret v3
}
```

In transformation mode a leading minus belongs to the input, a leading plus
to the expected output. Strip only that marker. Unmarked lines belong to
both. Parse the input, apply a leading `canon` if requested and verify
before the first registry pass and after
each pass. Verify the expected program independently. Raw input can require
canonicalization, as in `compact/keep-loop-and-diamond.vir`. Compare the
result under consistent signature, SSA and block renaming.
Preserve instruction order, control-flow edges, types,
operands, flags and memory attributes. In this example retaining `nuw` is a
failure. Keep byte-exact snapshots for printer, parser and verifier tests.

Compare pass reports separately and in order. `CHANGES: yes` enables
reporting. The expected report above asserts the pass, function, change
and instruction count. Also test `; EXPECT-REPORT: pass simplify @f: unchanged`.
Reject missing or extra reports. Keep existing equivalence inputs and
assertions through migration.

Use one projection reader in virtest, vtest, snapshot review and
`vir-mutate`. Before migrating a seed compare its projected input bytes
with the prior input, preserving comments and stripping new control
metadata. Resolve partial patterns to their full fixture before mutation.
A syntax error on a diff marker must never count as a successful seed check.

Keep `DOM: yes` fixtures such as `compact/keep-loop-and-diamond.vir` on
the byte-exact path until the reader supports ordered dominator expectations.
The eight `; dom` lines are independent of IR and pass reports. Mutate one
expected `idom`, `pre` or `post` value and require failure. For all existing
pass fixtures, test conversion back to the original input and expected
output byte for byte. Keep the legacy representation wherever this fails.
Round-trip storage alone does not preserve assertion strength. Keep exact
comparisons for numbering and format contracts. Require explicit review
before relaxing those checks to structural equivalence.

For focused checks, name a complete input fixture and a function. Match
the two projections against that function before and after the chosen pass.
An explicit ellipsis permits a gap within the function. Require unambiguous
anchors and consistent captures. Report the matching region and rejected
candidate on failure. Never infer executable input from missing context.

```diff
; INPUT: fixtures/add-chain.vir
; PASSES: simplify
; MATCH: partial
; FUNCTION: @f
...
-  v2:i32 = add v1, -16 nsw nuw
-  v3:i32 = add v2, 32 nsw nuw
+  v2:i32 = add v1, 16 nsw
...
```

`vtest --review` presents expected versus actual with context, then offers
accept, reject, skip, edit or quit per failure. Reconstruct the old input,
regenerate the diff against the new output and verify the input is unchanged
before atomic replacement. Refuse stale source hashes, crashes and failed
verification or equivalence checks. Require manual edits for partial patterns.
CI never approves snapshots.

For each pass exercise a change, a boundary where it must decline, and
semantic equivalence where modeled. Retain the existing `vir-equiv` corpus
check. Compare observable results on concrete inputs and report what was
actually compared. For opaque x86 operations add native differential execution
and scoped instruction checks. A pass changing a function alone establishes
no semantic guarantee.

## S4 — Scheduling and optimization levels

Use one task budget across suites, compiler pools and execution shards
within an invocation. The parent grants slots to children before dispatch.
On a shared host run separate contexts serially or divide the host budget
explicitly. Store stage durations by case, configuration and host class in
completed runs. Restore compact timing history in CI. Fall back to stable
ordering when history is absent or incompatible. Account
for nested compiler work, memory-heavy jobs and exclusive resources such as
Wine. Batch short cases and start historically expensive work early. Preserve
affinity for stateful steps. Distinguish the random ordering seed from each
generated input seed. Test that collection and case identities agree across
worker counts.

Run general PR cases at `-O0` and `-O2`, plus explicitly targeted levels.
Run all four levels on main. Keep the existing level-specific symbol and
region checks and mandatory pass-corpus levels. Measure the actual savings
by host against S0 since `CI_FULL` already narrows some PR jobs. Keep the
four-level local validation rule for codegen changes. A main-only failure
goes to the change author for reproduction and repair or revert. Add the
triggering level to that regression's required PR rows.

Share discovery and mapped inputs only. Defer frontend reuse until profiles
justify a separate design. The two general PR levels can preprocess different
programs. `src/driver/predef.cpp` changes `__OPTIMIZE__` and `__NO_INLINE__`
at O0 and defines `__OPTIMIZE_SIZE__` for size optimization. A future pilot
must exercise all three macros, prove immutable analysis across job-region
resets and check output against independent compilations.

## S5 — Inputs for a follow-up coverage proposal

Measure the compiler implementation itself. VIR instruction-form coverage
and pass counters remain separate reports. Instrumenting only the programs
compiled by vcc would miss the code this gate is intended to exercise.

Implement instrumentation and executable-line mapping in vcc. Assign
source regions before optimization, including executable regions with zero
hits. Emit a versioned vroom mapping and instrument the generated program
with lightweight hit recording. A native runtime merges worker-local hits
by build and region ID. vtest reads the mapping, reports missed lines and
applies policy. Keep workers' crash evidence distinct from a complete map.

First compile small known-answer programs with vcc and check both taken and
untaken lines. Then use vcc to build instrumented compiler components and
exercise them through real suites. Expand the measured set as self-hosting
allows. A host-built compiler running instrumented test programs does not
measure its own source. Record unsupported components and targets explicitly.
Do not enable a whole-compiler gate while required components are unmeasured.

Clang and GCC may act as development oracles on the same fixtures. Compare
line attribution and investigate differences in optimization and macro
expansion. Neither compiler, its coverage file formats nor external reporting
commands are dependencies of routine collection, reporting or gating.

Record build ID, instrumented targets, worker completeness, cache use and
base, head and tested tree IDs. For a tested merge, compute its diff against
its base parent in tested-tree coordinates. For a head build use the merge
base to head. Test a base change that moves a function and inserts unrelated
lines. Only PR contributions should count.

The follow-up should target always-on validation coverage and an uninstrumented
benchmark build. Bypass result caches for required execution, preserve partial
counters on crashes and flag missing data. Qualify backend support per host,
including macros, templates, generated files and platform-only code. Report
changed executable lines before selecting a threshold or enabling a gate.
Document reviewed exceptions for unreachable defensive paths. Avoid blanket
exemptions for failure handlers.
