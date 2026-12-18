# SEP-3 — Native test collection, fixtures and recorded runs in vtest

Proposed, 2026-12-18. Based on main at `d635974ae7`.
Follows [PLAN-tests](../doc/PLAN-tests.md). All new interfaces below are proposals.

## Decision

Make vtest the single entry point for developers and CI. Keep its in-process
compiler, linker, native loaders and worker isolation. Give every suite the
same collection, parametrization, scheduling and reporting rules. Define
named runs and fixtures in C++ alongside the suites. Retire CTest when each
job has a verified replacement. CMake continues to build the tools.

The first delivery is a failed CI run that a developer can inspect offline.
A developer should be able to see the failing input, comparison or stack,
open the exact binary with matching symbols, and get a command to reproduce
the case without first rebuilding the compiler or repeating the suite.

## Status

| Stage | Exit condition | State |
|---|---|---|
| S0 | Inventory jobs, cases and costs at a pinned revision | Proposed |
| S1 | Account for every selected case and archive CI failures | Proposed |
| S2 | Collect parametrized cases and inject fixtures in pilot suites | Proposed |
| S3 | Migrate source directives, VIR comparisons and snapshot review | Proposed |
| S4 | Schedule the PR and main matrices under one CPU budget | Proposed |
| S5 | Report changed-line coverage, then qualify a gate | Proposed |
| S6 | Demonstrate job parity and remove CTest registrations | Proposed |

## Problem statement

A case can pass through the build/run path in `src/bin/vtest/suite.cpp`,
a snapshot probe in `snapshot.cpp`, or a custom judge in `check.cpp`.
They differ in what they record and what counts as success.

* With `-x`, a check worker can return before judging a case. Its untouched
  `Verdict::why` is null, just like a pass. The summary subtracts failures
  from all selected cases. A green count can include work never done.
* A general suite's XFAIL marker can cover a failure at the wrong stage.
  A new linker failure can disappear behind an expected output mismatch.
* `suite-vir.cpp` has both texts but reports a line number and byte counts.
  The POSIX check workers already save some replay journals. Other paths
  can leave only a first diagnostic or a signal number.
* On x86, `src/tests.cmake` writes JUnit under `vtest-out/`. The failure
  upload in `.github/workflows/x86.yml` takes `ci-logs/`. The separate
  build artifact expires after one day.
* CMake loops over optimization levels and verification flags. Suites
  independently expand targets, languages, seeds and linker modes. Even
  listing `asm-random` can materialize programs before filtering.

This makes it hard to answer three questions after a red job. Which exact
configuration failed? What did it produce? Which other cases actually ran?

## Rationale and alternatives

[pytest collection](https://docs.pytest.org/en/stable/how-to/parametrize.html)
and [fixtures](https://docs.pytest.org/en/stable/how-to/fixtures.html)
give test authors a concise model for generating cases and requesting
resources. A pytest adapter would introduce Python and leave native batching,
crash handling and compiler state in vtest. Local parallelism already exists
through the task pool and process shards. We do not need xdist or a second
scheduler. CTest's job-level view cannot explain failures inside those batches.

Borrow [nextest's recorded runs](https://nexte.st/docs/features/record-replay-rerun/),
[Jest's interactive snapshot review](https://jestjs.io/docs/snapshot-testing),
[Rust compiletest's revisions](https://rustc-dev-guide.rust-lang.org/tests/compiletest.html)
and [FileCheck's scoped assertions](https://llvm.org/docs/CommandGuide/FileCheck.html).
Keep the runner, generator and reports native. Avoid a general plugin system,
an embedded scripting language and a second configuration language for CI.

## Implementation constraints and performance

Apply the repository's C++ rules to the runner, generator, generated code,
coverage runtime and reporters. No C++ standard library runtime dependency.
Only the header-only, non-allocating facilities allowed by
`vtest check std-headers` may be used. No STL containers, owning strings,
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
  Publish compact worker events through bounded buffers with a crash-safe
  current-case record. Format diffs, symbolize stacks and copy large
  artifacts only on failure or explicit request.
* Measure the cost of the passing path with recording and coverage enabled,
  then isolate each cost. Track instructions and heap calls per selected
  case, setup hits and misses, bytes written and scaling at one and six jobs.
  Include exact-ID selection from a large matrix and a no-op fixture chain.
  Verify zero incremental heap calls in warmed fixture dispatch. Compare
  identical matrices before claiming a speedup from framework changes.
  Investigate repeatable regressions before migrating the next family.

## S0 — Establish the baseline

Inventory `src/tests.cmake`, `src/ci-tests.cmake`, presets and workflow
commands by host. Record guards, dependencies, exclusive resources, timeouts,
flags, case IDs, expected failures and dropped cases. Include standalone
executables and source checks. Record cold and warm collection time, wall
and CPU time, peak memory, process and frontend job counts, and artifact
bytes for representative runs at `-j 1` and `-j 6`. Use the same inputs,
build and seed for comparisons. No speedup is assumed here.

## S1 — Preserve the evidence

### Identity and outcomes

A case is a test with a resolved parameter tuple. Use a repository-relative
name, test function and ordered, escaped parameter names and values. Reject
duplicate IDs. Never derive names from discovery order, addresses or worker
numbers. Store the context, effective flags and build identity alongside
the ID so previous failures from incompatible runs cannot collide.

Record selection before dispatch. A parent process journals starts and
completions, including fixture setup and teardown. Each selected case gets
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

### Run archive

Write a versioned manifest and append-only events to a unique run directory.
Derive terminal output, JUnit and summaries from the same events. Flush enough
state before entering crash-prone code for the supervisor to identify an
interrupted case. Preserve partial archives when a worker dies.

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

Use a final CI upload step even after test failures. Do not copy a worker's
whole environment or duplicate build trees per case. Cap optional large
files and report truncation. Preserve the first failure if a diagnostic
rerun produces richer output or passes. A recorded worker sequence helps
reproduce state leaks but cannot reconstruct an arbitrary thread interleaving.

```text
vtest show <archive>                       inspect without executing code
vtest show <archive> --failed
vtest rerun <archive> --case <id>          execute the recorded configuration
vtest debug <archive> --case <id>          locate the matching binary and symbols
```

Keep existing `--replay FILE` for executing an ordered worker journal.
Print the exact quoted rerun command and archive path with each failure.
Test the archive reader on a clean machine without a checkout, with a missing
symbol bundle, a mismatched build ID and a truncated journal.

## S2 — Collection, named runs and fixtures

One invocation chooses one named run and resolves one immutable context.
It describes the host, execution runtime, defaults, capabilities, seed and
resource budget. Native and Wine runs are separate invocations. A compile-only
test may still vary the target. Process-wide options take effect before
worker initialization. Never mutate the process environment between threads.

A suite may define its run, collection hook, fixtures and tests in one C++
file. Shared runs such as `pr` and `full` live in a common translation unit.
The following sketches show the intended interface.

```cpp
void cache_replay(RunBuilder &run)
{
    run.select_suite("c2y-cache");
    run.environment("VCC_DR", "1");
    run.environment("VCC_DR_GAIN", "0");
    run.isolation(Isolation::Process);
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

### Dependency injection

```cpp
VTEST_FIXTURE
VirModule before(Source &source)
{
    return compile_vir(source);
}

VTEST_FIXTURE
VirModule after(const VirModule &before, Pass &pass)
{
    return apply_pass(before.clone(), pass);
}

VTEST
void equivalent(const VirModule &before, const VirModule &after)
{
    EXPECT_EQUIVALENT(before, after);
}
```

Parameter names select fixtures, allowing two values of the same type.
The host compiler checks generated calls. Resolve names in the suite and
explicitly imported shared fixtures. Diagnose ambiguous bindings, cycles,
missing dependencies and invalid lifetimes at their declarations.

A small native build tool reads marked declarations and emits descriptors
and typed invocation wrappers into the build tree. Include generated code in
the declaring translation unit so internal linkage works. Limit the first
version to named free functions with explicit return types and named
parameters. Reject unsupported declarations with locations. Keep function
bodies opaque and build the generator independently of the compiler under
test. Compare build cost and diagnostics with explicit registration in the
pilot before expanding the annotation grammar.

Construct fixtures lazily and tear them down in reverse dependency order.
Default to case scope. Session and suite scopes share immutable data, worker
scope owns mutable compiler resources, and source scope may reuse a frozen
input under a complete compatibility key. A long-lived fixture cannot retain
a shorter-lived dependency. Include all transitive parameter values affecting
the fixture in its key. A worker-local instance stays with its worker.

Use RAII on normal paths. A supervisor owns temporary directories and child
processes across crashes. Discard poisoned workers and their mutable fixtures
after abnormal unwinding. Test teardown failures and setup that fails halfway.

### Selection and presentation

```text
vtest --run pr -j 6
vtest --run verify --collect --group-by pass
vtest --run full -k 'overflow and not vector' --param opt=2
vtest --run cache-replay --explain <id>
vtest --fixtures-per-test <id>
vtest --setup-plan <id>
vtest --failed --durations 20
vtest --order random --seed 317456891
```

List suites, markers, fixtures and named runs from the registry. Explain
effective flags, fixture dependencies, parameter origins and selection reasons.
Update `src/test/README.md` and generate option and directive reference text
from the implementations. Keep exact case IDs usable without expression parsing.

Print errors only by default. Offer summaries, slow cases and setup timings
on request. Use color on capable terminals, honor `NO_COLOR` and keep CI
output plain. An optional TUI consumes the same events for progress, filtering
and browsing failures. It must not affect scheduling or captured bytes.

## S3 — Test inputs and comparisons

### C and C++

Use a reserved line-comment prefix and one typed directive parser. Source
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
vir 1
target x86_64-linux
sig %s0 = (int) -> int

func @f %s0 {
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
both. Parse and verify both programs. Run the named pipeline on the input.
Compare the resulting structure with the expectation under consistent SSA
and block renaming. Preserve instruction order, control-flow edges, types,
operands, flags and memory attributes. In this example retaining `nuw` is a
failure. Keep byte-exact snapshots for printer, parser and verifier tests.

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

Use one task budget across suites, compilation and execution shards. Account
for nested compiler work, memory-heavy jobs and exclusive resources such as
Wine. Batch short cases and start historically expensive work early. Preserve
affinity for stateful steps. Distinguish the random ordering seed from each
generated input seed. Test that collection and case identities agree across
worker counts.

Run general PR cases at `-O0` and `-O2`, plus explicitly targeted levels.
Run all four levels on main. Keep the existing level-specific symbol and
region checks. This halves the general four-level case count on PRs. Measure
elapsed time separately. The trade-off is later detection of bugs confined
to the omitted configurations.

Share discovery and mapped inputs first. Profile before sharing frontend
state. `src/driver/predef.cpp` changes `__OPTIMIZE__` and `__NO_INLINE__`
at `-O0`. The same file can denote different programs. A reuse key must
cover effective preprocessing and semantic options, target, language,
headers and dependencies. Fall back to independent compilation on unknown
inputs. Freeze shared analysis and give every lowering fresh mutable state.
Compare diagnostics, objects and execution against independent jobs on main.
Include a canary whose source changes under `#ifdef __OPTIMIZE__`.

## S5 — Coverage of changed compiler lines

Measure the compiler implementation itself. VIR instruction-form coverage
and pass counters remain separate reports. Instrumenting only the programs
compiled by vcc would miss the code this gate is intended to exercise.

The host compiler currently builds vtest and the compiler. Pilot build-time
instrumentation that supplies a complete executable-region map and hit IDs
to a native runtime. Evaluate [source coverage mapping](https://llvm.org/docs/CoverageMappingFormat.html)
and [instrumentation callbacks](https://clang.llvm.org/docs/SanitizerCoverage.html).
Callbacks alone do not describe all unexecuted source lines. Choose the
implementation after measuring mapping fidelity, portability and overhead.
Keep merging, reporting and gating in vtest without external report commands.

Collect hit bitmaps by default in validation builds. Merge workers by build
ID, then combine source locations across compatible jobs at the same revision.
Keep performance benchmarks uninstrumented. Record missing shards, crashes
and unmapped regions as incomplete. Never treat missing data as full coverage.

Intersect executable source lines with added or modified lines relative to
the PR merge base. List uncovered locations and the responsible build targets.
Establish attribution for macros, templates, generated files and platform-only
code with small known-answer tests. Report first. Enable a required gate only
after comparing the maps with those fixtures, measuring overhead and agreeing
on exclusions. The proposed gate requires every changed executable compiler
line to be exercised or have a reviewed exception. Incomplete required data
blocks the gate. A global percentage cannot compensate for a missed change.

## S6 — Migration and acceptance

1. Adapt the existing build/run, snapshot and custom check paths to emit the
   common outcomes before changing their execution. Add runner self-tests
   for fail-fast, wrong-stage XFAIL, dead workers, timeouts and blocked cases.
2. Pilot collection and fixtures on `c2y-cache`, `asm-random` and `vir-shape`.
   Confirm that filtering one ID avoids setup for all unrelated cases.
   Exercise cache isolation, seed replay and fixture cleanup under failure.
3. Compare old and new selections, dispositions, diagnostics and artifacts
   on identical inputs. Record intentional corrections separately. Migrate
   one suite family at a time. Preserve existing CLI entry points during
   the transition.
4. Replace CTest jobs with named runs per host. Compare against S0 including
   resource locks, setup dependencies, failure propagation and required case
   counts. Demonstrate offline diagnosis from a deliberately failing CI job.
   Remove each registration only after parity. Remove the last CTest bridge
   when every supported job has passed this comparison.

Open implementation choices are the fixture annotation grammar, the portable
crash-capture mechanism per host, archive size and retention limits, and the
coverage mapping backend. Record measurements and resolutions under the
corresponding stage as work lands.
