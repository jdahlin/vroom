# Plan: a compiler that neither crashes nor miscompiles

Open steps with an issue: [#2096](https://github.com/jdahlin/vroom/issues/2096), [#2097](https://github.com/jdahlin/vroom/issues/2097), [#2098](https://github.com/jdahlin/vroom/issues/2098), [#2099](https://github.com/jdahlin/vroom/issues/2099), [#2100](https://github.com/jdahlin/vroom/issues/2100).

(Scripts named here that are no longer in the tree: `cxx-fe-bench.py`, `vir-alloc.py`.)

From a review of 2026-12-06.  **Status (2026-12-24)**: R1 done; R0, R2 and R6
in part (the allocation checker runs on every compile, the verifier in CI); R7
done (every optimization is a VIR pass, compared with the interpreter by `vtest
vir-equiv`); R4 is void, since the compile server vccd was removed on
2026-12-14; R5 and R9 in part (`asm-random` nightly); R3, R8, R10 and R11 open.
The last section has the details.

## Aim

Two failures, in rising order of harm:

1. vcc stops on some input with a signal, an abort or a hang;
2. vcc produces an object that does something else than the program says.

A compiler cannot be proved free of bugs by testing.  What it can do is make
sure a bug shows as the first kind, contained to one translation unit and
reported with its place, instead of the second.  That gives four rules:

- **A bug in vcc ends one translation unit with an internal error.**  Never
  undefined behaviour of vcc itself.
- **A check that runs only when asked for protects nobody.**  What guards
  users is compiled into the release build and runs on every compile.
- **Transform, then verify.**  "Refuse, do not guess" holds in the front end
  today; the same must hold after every transformation of the code.
- **Every failure found becomes a regression input**, and every class of
  failure a generator.

## Steps

### R0 Baseline

Measure before changing anything, so that each later step has a number:

- crashes per 100,000 token-level mutants of the C and the C++ tests, release
  and ASan build (the review's probe found 3 sites in C in the release
  build; the ASan run is open);
- crashes on generated extremes of depth and width (a left-deep operator chain was one);
- the cost of the C++ front end's checks when compiled in
  (`cxx-fe-bench.py`);
- the cost of the verifier and of the allocation checker per function at
  each level (`vir-alloc.py time`, `-fvir-passes=time`);
- how many functions of the suites the verifier rejects today at `-O1` and
  `-O2`.

### R1 The checks that exist, in every build

- Compile `check_element` (`owned.h`), `check_present` (`optional.h`),
  `Analysed::value()` and the payload check of `semantic_node` without
  `VCC_ASAN`.
- Give `common::vspan` a checked subscript and a constructor that takes a
  count, not any integer: a block passed as a length then does not compile or does not run.
- Drop `-D_GLIBCXX_NO_ASSERTIONS`; build with the library's hardened mode.
- The same for the per-function arrays of the VIR builder and the
  lowerings: one accessor that checks, no raw `V->insns[v]` with an index
  that came from another table.

The cost is a compare and a predictable branch per access.  Google reports
about 0.3 % for hardened libc++ across its services; the front end's own
number comes from R0.  A check that is too hot gets a faster form, not an
`#if`.

Done when: a release build reports an out-of-range index or a `value()` of
none as an internal error, and the budget of R0 is kept or the excess is
accepted in writing.

### R2 One internal error path

- `VBUG` and a new `VCHECK(condition)` end the job the way `job_fail` does:
  message with file and line, then out through the job's jump buffer.  No
  `abort()` inside a job.  The 77 `abort()` calls become one of the two.
- The message names the translation unit and says where vcc saved what
  reproduces it: the command line and the preprocessed source (clang does
  the same on a crash).  A distinct exit status, so that a build system and
  the harnesses can tell "vcc is wrong" from "the program is wrong".
- Every `switch` over an enumeration in the lowerings and the analysis ends
  in a refusal or a `VBUG`, never in the most common case.
  `-Wswitch-enum` plus a lint for `default: break;`.
- State invariants where modules meet: what the analysis promises the
  lowering, what the builder promises VIR, what the allocator promises the
  lowering.  LLVM, for comparison, carries roughly one assertion per
  hundred lines; start with the functions over 250 lines.

Done when: no `abort()` is reachable from a job; the harnesses fail a test
on the internal-error status; a deliberately broken index in a test build
gives the message and a reproducer.

### R3 Recursion has a bound everywhere

- Every function that can call itself, directly or through others, on input
  of unbounded depth asks the stack guard first.  A lint finds them
  (clang-query for direct recursion; the call graph for cycles) and CI
  fails on a new one without the guard.
- Chains are loops: a left-deep operator chain in the analysis,
  a declarator in `type_spell`, an initializer list.
- Under it, a net: each job runs on a large stack of its own (reserved, as
  the regions are, mapped where touched) with a guard page, and the fault
  handler runs on an alternate signal stack, so that an overflow the guard
  missed is reported as "nesting too deep" for that translation unit.
- Time that grows faster than the input is a hang by another name: 64,000
  nested parentheses take 1.9 s to refuse.  Stop reading at the limit.

Done when: generated depth and width extremes (parentheses, braces,
pointers, templates, operator chains, initializers, each to 10^6) end in a
diagnostic or compile, in both front ends, in under a second each.

### R4 Containment in vccd

Void: there is no server any more.  One `v++` process compiles one command.

### R5 Fuzzing as a nightly job

- `fuzz-cc` and `fuzz-cxx`: libFuzzer targets that parse, analyse, lower
  and generate code at `-O2` in process, under ASan and UBSan, with a
  token-aware mutator and `c.dict`, seeded from `src/test/vcc`,
  `src/test/cxx/run` and the standard's examples.
- The extremes of R3 as generators.
- A VIR target: random units from `vtest vir` through the
  allocator and both lowerings with the verifier and the checker on.
- A fixed budget of CPU hours per night; a finding gets a minimal input in
  `test/fuzz/regress`, as today.

Done when: the job runs nightly and a release needs N CPU hours without a
new crash (the number goes into `PLAN-release.md` G1).

### R6 The verifier and the allocation checker on every compile that counts

- CI passes `-fvir-verify -fvir-check` at `-O1` and `-O2` as well; today
  the default level runs unverified.
- From R0's cost: on by default in the release build if it is cheap enough.
- A rejected function is an internal error (R2), with the function in the
  reproducer.
- The checker learns what it cannot see today: a returns-twice call
  (after one, no two values may share a spill slot), and the
  folds the lowerings do after allocation, or those folds move in front of
  the allocator.

Done when: the verifier rejects no function of the suites at any level, CI
runs it at all four, and a spill slot shared across a `longjmp` fails the
checker.

### R7 Optimizations on VIR, one pass a file, tested alone

- Each optimization of `codegen/vir/` becomes a pass in VIR's registry with
  tests in the text form (`virtest --passes=NAME`), the verifier after
  every pass in CI.
- `virtest --run`: a reference interpreter for VIR.  With it, a pass is
  checked by running a function before and after on random inputs: cheap
  translation validation, and the oracle for fuzzing one pass.
- One mechanism for forwarding stores and deleting dead ones in place of
  eight, with its alias rules written once.
- The same pass list for both targets; what is x86-only moves to the x86
  lowering.
- Last, after the C++ work and on a subset first: the simplifier's rewrite
  rules as data, each proved once by an SMT solver for the widths it
  applies to.

Done when: no optimization runs on the pre-IR, and removing any one pass
changes no test's result except its own.

### R8 The C++ front end keeps its promise under speculation

- A trial (a speculative instantiation, a conversion tried for overload
  resolution) has three results: viable, not viable, unknown.  A refusal
  inside makes it unknown, and unknown makes the enclosing decision
  unsupported unless another rule shows the candidate could not have won.
  First measure how often a refusal is erased today in a declaration that
  ends well-formed (67 sites cut `unsupported` back), over clang's tests,
  Stockfish, json and V8.
- At the end of lowering, every symbol the unit uses and must define here
  (a used inline function, an instantiation, an implicit member, a virtual
  table) has a body; else the unit fails.  No weak undefined symbol that is
  0 at run time.
- A verifier for the C AST the lowering builds (operand and node types,
  lvalues, casts, declared symbols), in CI over `src/test/cxx/run` and in
  every checked build; the semantic tree's checker the same way.
- A limit is a diagnostic of its own (constant evaluation steps,
  instantiation depth, nesting), and a syntax error always gets one; none
  of them leaves as "not implemented yet".
- Mode is an argument, not a member: what `enter_instantiation` saves by
  hand is one record, saved and restored as a whole.

Done when: the count of erased refusals in well-formed declarations is 0 or
each is justified in a table, and the AST verifier passes every run test.

### R9 Random differential testing

- Csmith and YARPGen (C and C++) nightly, each target at `-O0` to `-O3`,
  against clang; a difference is reduced with cvise and becomes a test.
- VIR by itself: `vtest vir-random` (2026-12-25) runs random functions in the
  interpreter before and after every pass, no compiler or reference needed.
  Done for branches, loops, vectors, memory and a function's calls to itself, for
  x86-64 and arm64.  Not generated: other calls, exceptions, x86 operations, `rotl`,
  `fma`, `f2u`, `vshuffle`, `vwiden`/`vnarrow`, `vjoin`, `psub`, `p2i`/`i2p`, atomics,
  `alloca` and vectors of 256 bits.  The suite's copy of `-O2`'s order is only checked
  to name every pass.
- Equivalence modulo inputs on the existing run tests: delete or change
  code that a run does not execute; the output must not change.  It finds
  optimizer bugs without a second compiler.
- Hand-written suites for what generators do not make: `setjmp`/`longjmp`,
  `volatile`, atomics, signals, alloca, computed goto, each on both
  targets.

Done when: the nightly job exists and `PLAN-release.md` G1's hours are met.

### R10 Two targets, one set of facts

- What every lowering must know about a function (it calls a returns-twice
  function, it has a frame others read, which registers a call clobbers)
  is computed once in shared code and handed to the lowering, so that one
  target cannot forget it.  The three lists of returns-twice names become
  one, with `vfork` and `getcontext`.
- A fix in one lowering comes with the test that shows the other is right.

Done when: the returns-twice rule has one implementation for both targets.

### R11 vcc compiles vcc

Stage 2 equals stage 3 byte for byte, and the suites pass with the stage-2
compiler (`PLAN-release.md` G2).  It needs the C++ front end to compile
vcc's own sources; until then, the largest C++ program vcc builds and runs
(Stockfish, then V8's d8) plays that part in CI.

## Order

R0, then R1, R2 and R6 (cheap, and they turn silent failures into loud
ones), R10, R3, R5, R8, R9, R11.

## Status

R0 partial: the ASan mutant run and the generated depth and width extremes are still open (2026-12-06, x86-64 Linux host, release build of main at aeb50bd96):

- Mutants (`mutprobe`, token-level mutations of `src/test/cxx/run`, `vcc`
  and gcc-torture tests, each through `-fsyntax-only`, `-O0`, `-O2`, `-O3`,
  seed 21): 1000 C++ and 1000 C, 0 crashes, hangs or internal errors (97 C
  and 144 C++ mutants were accepted, so code generation ran).  The earlier
  review probe found 3 crash sites in C with other seeds (its mutant count
  was not recorded); the ASan run is still open (needs the ASan build).
- Cost of the front end's checks: `cxx-fe-bench.py` baseline 11398.9 M
  user instructions over 2504 programs (the number R1 compares against).
- Allocator: `vir-alloc.py time` 55-125 ns per instruction (budget 200,
  target 60); the checker is not in that figure.
- Verifier and checker: `src/scripts/vcc-ctests.py --suite vcc -O1 --vflags
  '-fvir-verify -fvir-check'` 29.4 s against 9.1 s wall without (cold cache for the first),
  498/498 pass at -O1 and -O2: the verifier rejects no function of that
  suite at either level.
- Extremes of depth and width: not measured here (R3 owns the generators).

R1 done (2026-12-06): `check_element`, `check_present`, `Analysed::value()`
and `semantic_node`'s payload check compile in every build (an internal
error, `[[unlikely]]`, the failure one argument-less cold call);
`-D_GLIBCXX_NO_ASSERTIONS` is gone from the C++ front end's flags and its two
clang-based audits (it cost nothing measurable); `vspan_range::operator[]` is
checked (one unsigned compare, so a negative index fails too) and `vspan`
takes only an integer count.  The checked subscript found one at run
time: `condition-merge.cpp` passed a block as the length, now a separate
argument.  Cost: `cxx-fe-bench.py` +1.57 % instructions against the
0.5 % budget, all of it `check_element` (with it off: +0.05 %); the
out-of-line failure did not recover any.  Accepted in writing for now: one
compare and branch per table access (a profile with `check_element` out of line, 3330 samples over 66 programs: 2.5 % of instructions in it, spread over ~60 callers with at most 4 samples each, so there is no hot site to fix; the way down is indices valid by construction, minted only by their table, with the check kept where a raw integer becomes an index); the way down is fewer subscripts in the
hot loops (iterate, hoist the count), measured with the same harness.

R1, dangling references (2026-12-10): a reference into an `OwnedArray` kept
across an append reads freed memory once the array moves.  In the ASan
build an array under 1024 elements now grows by exactly what it needs, so
every append moves it (ASan's realloc never grows in place) and such a read
is reported (in the system allocator's storage: under `-fpch-image` the image
allocator grows within a size class in place); larger arrays still double.  `OwnedArray`'s `operator[]`,
`back()` and `append` are `[[clang::lifetimebound]]`, so `-Wdangling` catches
a reference into a temporary array.  The first ASan cxx-run found two
(`vir-direct-constant-references`, `constexpr-reference-not-odr-used`): the
VIR builder holds `const SemanticNode &` across constant evaluation, which
adds nodes.  The semantic tree's nodes are a `StableArray` now (reserved,
never moved), as the type and entity tables are, which fixes all 76 such
references at once, and costs nothing: `cxx-fe-bench.py` -0.19 %
(appends no longer copy).  ASan cxx-run -O0 and -O2 and cxx-sema over
clang's tests report nothing else.

R1, runs of a table (2026-12-10): a record's run read as
`table[r.first + i]` was checked against the table, not the run, so an
off-by-one read the neighbouring record's element.  `StableArray::run`
returns the run as a `CheckedSpan`, `OwnedArray::run` as a `TableRun`, which
reads through the table on every access (the table may move under an
append); each is checked once against the table, and
`template_parameters_of(r)` gives a template's parameters; about
40 loops iterate the run and 19 subscript it.  `cxx-fe-bench.py`
+0.002 %: the range-for loops drop their per-element check.  About 480
`x[first + i]` subscripts are left, most indexing two tables with one
counter.

R2 done in part (2026-12-06): `VBUG` and the new `VCHECK(condition)` print
"vcc: internal error: FILE:LINE: message (compiling TU; this is a bug in vcc)"
to the job's diagnostics, then leave
through the job's jump buffer; the driver ends the job with status 70
(`common::internal_error_status`, `job_failure_status()`).  Without a job
(a standalone tool, a worker thread) the process exits with 70.  Every
`abort()` of the tree outside tests and `runtime/` is gone: allocation
failures are `out_of_memory()`, a full table `job_fail_table_full`, a limit
`job_fail`, an impossible case `VBUG`.  `vcc-driver.py` checks the status and
message (`VCC_TEST_VBUG`), `vtest stress` counts 70 as a crash and
`vcc-ctests.py` as a failure of category `internal`.  Open: the saved
reproducer (command line and preprocessed source) is not written yet; the
`-Wswitch-enum` and `default: break;` lint; the invariants at module borders.
Checked: vcc suite, cxx-run (10020), vcc-stress,
common-test pass; `quality.py --check` fails on 13 numbers on main already
and on fewer here.

R6 (2026-12-15): the allocation checker runs on every function of every compile
(`-fno-vir-check` leaves it out).  A refused allocation, or with
`-fvir-verify` a refused function, is an internal error naming the function:
status 70, no object, and no second attempt with fewer locals promoted, which
could hide it (`virbuild_allocation_check`, one for both targets).  Instructions on x86-64, checker alone:

| File | `-O0` | `-O2` |
|---|---|---|
| SQLite's amalgamation, before | +27.6 % | +17.0 % |
| names formatted only for a failure | +13.3 % | +9.3 % |
| no second round when nothing failed, blocks visited in order | +6.1 % | +3.4 % |

(Stockfish, before those changes: search.cpp +3.4 %, +2.8 %; position.cpp +0.9 %, +1.0 %.)
Since 2027-01-01 the checker runs in every compile only in a compiler built with
`VCC_CHECK_ALLOCATION`, the default on CI's runners; elsewhere `-fvir-check` asks for it.
The verifier stays `-fvir-verify`, +5.7 % and +2.5 % on SQLite, on in CI's `checks` job:
the C suites, `cxx-run` and `eh` at `-O0` to `-O3`, after every pass.  Not
measured: the kernel.
