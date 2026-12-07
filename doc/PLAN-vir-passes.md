# Plan: VIR's optimizer on VIR (steps V0, P0-P10)

Status: proposal, 2026-12-07.  Nothing in it is started.

## Why now

Every optimization at `-O1` and up runs on the builder's pre-IR
(`src/codegen/vir/`), which has no text form, parser or verifier.  VIR has
all three and a pass registry (`include/vir/pass.h`, `src/vir/pass-list.cpp`,
PR #203), but the registry holds one row, `compact`, and the compiler runs no
VIR pass.  The owner decided on 2026-11-13 that the optimizer lives on VIR
(`doc/quality/DESIGN-vir-optimizer.md`); step 4.1 of `doc/quality/WORK-vir.md`
(the first pass, `redundant-extensions`) never landed.

Code like V8's needs inlining across functions, alias analysis, LICM, GVN
across blocks and exception edges.  Added to the pre-IR, that growth lands
where no pass can be tested alone.  This plan moves the optimizer first and
grows it after.  It is `PLAN-robustness.md` R7 made concrete; R7's "done
when" is this plan's.

## What is there today

The builder's table (`codegen/vir/pass-table.cpp`), in order: `thread`,
`rpo`, `preds`, `seal`, `promote`, `trivial`, `dead-params`, `unroll`,
`simplify`, `aggregate-copy`, `vector-elements`, `slot-address-loads`,
`promote-again`, `trivial-again`, `dead-params-again`, `simplify-again`,
`condition-merge`, `simplify-merged`, `if-conversion`, `unroll-converted`,
`simplify-unrolled`, `vectorize`, `join-blocks`, `address-clone`,
`carry-placement`, `split`, `slot-uses`, `to-vir`, `canon`.

They fall into three kinds:

| Kind | Rows | Where it ends |
|---|---|---|
| Construction (SSA from the walker) | `thread`, `rpo`, `preds`, `seal`, `promote`, `trivial`, `to-vir`, `canon` | stays in the builder; becomes "build SSA, minimal" |
| Optimizations | `dead-params`, `simplify` (`rules.cpp`, `value-numbering.cpp`, `load-forwarding.cpp`), `aggregate-copy`, `vector-elements`, `slot-address-loads`, `condition-merge`, `if-conversion`, `unroll`, `vectorize`, `join-blocks`, `carry-placement` | VIR passes, one file each in `src/vir/pass/` |
| Target-shaped preparation | `address-clone`, `split`, `slot-uses` | a lowering's prepare step or a VIR pass reading target facts |

Store forwarding and dead stores happen in eight places (REVIEW-cxx-codegen
4.2): the walker's known values, the builder's store table, slot promotion,
value numbering, far loads, aggregate copies, dead stores at emission and
arm64's record pass.  Some optimizations are x86-64 only (cross-block
numbering of pure operations, kept selects), and x86 mnemonics sit in the
shared simplifier (`rules.cpp:195-311`).

## Rules for every step

- **Identity first.**  A port is byte-identical: `bench/vcc-same.py --base
  DIR -j 6` at `-O1`, `-O2`, `-O3`, arm64 and x86-64 (P0 adds the x86-64
  modes `x1` and `x3` beside `x0` and `x2`).  A port that cannot be
  identical says which outputs differ and why, and shows the suites green at
  all levels.  Behaviour changes come in their own PR after the port.
- **Tests in VIR's text form.**  Each pass has `src/test/vir/pass/NAME/*.vir`
  (`; PASSES: canon,NAME`), run by `bench/vir-test.py`, and each test fails
  with the pass removed (memory: codegen changes need tests).
- **Verifier after every pass in CI** (`-fvir-passes=verify`), at every level.
  Verification must not change which rows run: at `-O1` the optional rows
  stay off with `verify` given (P0 makes it so).
- **Compile time: measured, not gated.**  Architecture first (owner,
  2026-12-07): no budget per port.  Each PR records `bench/vbench.py`'s
  instruction count in its step's status; after P7 a separate step (P10)
  wins back as much as possible.  Numbers go in
  the step's status here.
- **One pass, one PR.**  The pre-IR version is deleted in the same PR that
  ports it; no pass exists twice.
- **Off switches** follow the policy: a pass clang always runs has none, our
  own get a `-f` row in `CC_OPTIMIZATIONS`.

## Steps

### V0 Validate the passes that exist today

Before anything moves, find out what each pre-IR pass does and whether it is
right, so a port has a reference and a pass's bugs are not carried over
unseen.  Per row of `codegen/vir/pass-table.cpp`:

- **Verifier between passes.**  Run `-fvir-passes=verify` on the C suites,
  SQLite, the kernel sample and Stockfish at `-O1`, `-O2`, `-O3`, both
  targets; list each failure by pass.  The table's own comment says the
  verifier rejects 10,741 functions and 31 tests miscompile when one row is
  left out: find out which rows leave non-verifying state for the next.
- **Leave-one-out.**  Each optimization row off in turn
  (`-fvir-passes=-ROW` over the suites; `bench/vir-passes.py --bisect` only
  bisects a suite that already fails): the suites must still pass (a pass the others depend on
  for correctness, not just speed, is a bug or a hidden contract, written
  down here).  Record what each row changes (`changed=`/`changes=`).
- **Shape tests.**  Each optimization row gets at least one C test
  whose output shows the row's effect and fails with the row off.  Required
  rows (`thread`, `split`, `seal`, ...) cannot be switched off: the verifier
  after them and the suites validate them, not row-off tests.  These are
  the reference the `.vir` tests of its port replace.
- **Differential runs.**  Generated programs (`bench/vcc-ctests.py` suites
  plus csmith-style random programs where available) at every level against
  clang, every row on and each row off.
- **Coverage.**  Coverage of `src/codegen/vir/` over the suites: a line of a
  pass no test reaches gets a test or is deleted before the port.  Line
  coverage for all passes; branch coverage (`llvm-cov gcov -b`) for the pass
  being ported, since a line can run with one outcome of its condition only.

Results, per pass: verified clean / bugs found (each fixed or a TODO.md item
with an `xfail`) / hidden dependency on another row.  V0 can run beside P0
and P1.

Done when: every optimization row has a status, a shape test and no
unexplained verifier failure.

### P0 The bridge: run VIR passes in the compiler

The pipeline runs a list of registry passes between `canon` and the
lowering (`codegen/vir/pipeline.cpp`), timed and named in
`-fvir-passes=` like the builder's rows; `bench/vir-passes.py` reports both.
Empty list at first: output identical.  Also `-fvir-dump-after=NAME` writes
the function as `.vir`, so a miscompile becomes a `virtest` case.

Done when: a test pass in the list shows in `-fvir-passes=time`, and a
dumped function round-trips through `virtest`.

### P1 `virrun`: an interpreter for VIR

`virtest --equiv` is reserved and unimplemented (`virtest.cpp:21`).  A
reference interpreter (integers, floats, memory as a byte map, calls to
stubs) lets every port check before/after on random inputs, and is the
oracle for fuzzing one pass (R5).  Small and slow on purpose.

Done when: `virtest --equiv --passes=X` runs the suites' dumped functions
before and after X and reports any difference.

### P2 The first port: `redundant-extensions`

DESIGN-vir-optimizer section 6, as designed: one analysis (known bits),
operand rewrites only, no CFG edit.  Proves the interface, the tests, and records
its compile time.

### P3 The editing layer and the CFG passes

Block splitting, edge redirection and block-parameter edits as one API on
`vir::Function` (DESIGN section 7).  Then port `join-blocks`,
`dead-params`, `condition-merge`, `if-conversion`.

### P4 The simplifier and value numbering

`rules.cpp` and `value-numbering.cpp` become `simplify` and `gvn` on VIR.
Numbering goes across blocks (dominator scope) for both targets; the x86
mnemonic strings leave the shared rules for the x86 lowering.  After P4
both targets run the same optimizer.

### P5 One memory pass

The eight forwarding/dead-store mechanisms become one pass with one alias
oracle (`src/vir/alias.cpp`: base + offset + size, slot escape, type-based
only if clang does it at the level).  Remove the others one PR at a time,
each identical or shown better on the suites, SQLite and the kernel
sample.  The walker's known values and arm64's record pass go last.

### P6 Loops: `unroll`, `vectorize`, `carry-placement`

Need the loop forest on VIR (`src/vir/loops.cpp` exists).  `vectorize` is
the largest file (2,676 lines); port it last in the step, behind TSVC
(`bench/vcc-tsvc.py`) loop counts unchanged.

### P7 The rest: `aggregate-copy`, `vector-elements`, `slot-address-loads`,
`address-clone`, `split`, `slot-uses`

Target-shaped rows move into the lowering's prepare step or read target
facts (DESIGN "Target facts").  The pre-IR is then construction only.

Done when (R7's): no optimization runs on the pre-IR, and removing any one
pass changes no test's result except its own.

### P8 New passes, on VIR only

In order of what V8 and Stockfish measure (`bench/v8/bench.py`,
`bench/stockfish/run.py`): inlining (`PLAN-vir-inline.md`), LICM, SCCP,
exceptions (`PLAN-vir-eh.md`).  Each starts as a VIR pass with tests; none
touches the pre-IR.

### P9 Register allocation at scale

Before the pass count grows: measure `vir/register-allocation.cpp` on V8's
largest functions (budget 200 ns per instruction, target 60, SPEC-vir 22.1)
and decide whether it needs work first.  Can run in parallel with P0-P2.

### P10 Compile time back

After P7, with the architecture in place: profile the VIR pipeline
(`bench/vir-passes.py`, `perf`), merge passes that walk the function for the
same facts, cache analyses across passes, and remove what the ports made
redundant.  Goal: at or below today's instruction count.

## Validation of each step

Every step above is accepted only on this evidence, recorded in its status:

| Step | Validated by |
|---|---|
| V0 | the per-pass table; bugs found have tests |
| P0 | identical output with an empty list (`vcc-same.py`, all levels, both targets); a dumped function round-trips |
| P1 | the interpreter agrees with native runs on the suites' functions it can run (a self-check against compiled code under qemu) |
| P2-P7, each port | byte-identical `vcc-same.py` (or, as the rules allow, the differing outputs listed with the reason and the suites green at all levels); `.vir` tests that fail without the pass; `virtest --equiv` before/after on the suites' dumps; V0's shape test still passes; compile time recorded; verifier on in CI at every level |
| P5 | also: SQLite, PostgreSQL and the kernel sample boot/test; a mutation run of the alias oracle (each rule weakened must fail a test) |
| P6 | also: TSVC loops vectorized and checksums unchanged |
| P8, each new pass | `.vir` tests, `--equiv`, suites at all levels, the measured gain on V8/Stockfish |
| P9 | ns per instruction on V8's largest functions, checker on |
| P10 | the profile and `bench/vbench.py` instruction counts before and after, against P0's baseline (the goal is reported, not a gate) |

## Order and parallel work

V0, P0 and P1 first, in parallel (different files).  P2 proves the
path.  P3-P7 in order, each pass its own PR; P9 any time.  Do the
robustness steps R1, R2 and R6 before P5: the memory pass is where a wrong
alias rule miscompiles silently.

## Questions for the owner

1. Is "identical first, improve after" right for every port, or may P4/P5
   change output in the same PR when the suites show it is better?
2. Should the walker's known values (P5's last piece) go at all at `-O1`, or
   stay as the cheap path?
