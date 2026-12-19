# Plan: VIR's optimizer on VIR (steps V0, P0-P10)

Status: in progress since 2026-12-07 (V0, P0, P1 and P2 done, P3 under way; see each step).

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

The builder's table (`codegen/vir/pass-table.cpp`, `virbuild_passes`), in order: `thread`,
`rpo`, `preds`, `seal`, `promote`, `trivial`, `to-vir`, `canon`, `dead-stores`,
`unroll`, `simplify`, `aggregate-copy`, `vector-elements`, `x86-vector-elements`,
`slot-address-loads`, `promote-again`, `trivial-again`, `simplify-again`,
`condition-merge`, `simplify-merged`, `if-conversion`, `unroll-converted`,
`simplify-unrolled`, `vectorize`, `dead-params`, `join-blocks`, `x86-operators`,
`address-clone`, `carry-placement`, `hoist-loop-loads`, `increment-sink`,
`shift-counts`, `compact`, `redundant-extensions` (`split` and `slot-uses` are part of
`to-vir`; the order before this plan is in each step's status below).  At V0 the
rows after `trivial` ran on the pre-IR, `to-vir` and `canon` last, with a
`dead-params-again` row; the ported rows now run on VIR after `canon`.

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

- **Identity first.**  A port is byte-identical: `src/scripts/vcc-same.py --base
  DIR -j 6` at `-O1`, `-O2`, `-O3`, arm64 and x86-64 (P0 adds the x86-64
  modes `x1` and `x3` beside `x0` and `x2`).  A port that cannot be
  identical says which outputs differ and why, and shows the suites green at
  all levels.  Behaviour changes come in their own PR after the port.
- **Tests in VIR's text form.**  Each pass has `src/test/vir/pass/NAME/*.vir`
  (`; PASSES: canon,NAME`), run by `vtest vir`, and each test fails
  with the pass removed (memory: codegen changes need tests).
- **Verifier after every pass in CI** (`-fvir-passes=verify`), at every level.
  Verification must not change which rows run: at `-O1` the optional rows
  stay off with `verify` given (P0 makes it so).
- **Compile time: measured, not gated.**  Architecture first (owner,
  2026-12-07): no budget per port.  Each PR records `src/scripts/vbench.py`'s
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
  (`-fvir-passes=-ROW` over the suites; `src/scripts/vir-passes.py --bisect` only
  bisects a suite that already fails): the suites must still pass (a pass the others depend on
  for correctness, not just speed, is a bug or a hidden contract, written
  down here).  Record what each row changes (`changed=`/`changes=`).
- **Shape tests.**  Each optimization row gets at least one C test
  whose output shows the row's effect and fails with the row off.  Required
  rows (`thread`, `split`, `seal`, ...) cannot be switched off: the verifier
  after them and the suites validate them, not row-off tests.  These are
  the reference the `.vir` tests of its port replace.
- **Differential runs.**  Generated programs (`src/scripts/vcc-ctests.py` suites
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

Status (2026-12-07): done.  The tools:
- `-fvir-passes=verify`'s pre-IR check now checks that every use is
  dominated by its definition (`preir-check.cpp`, on dominators it computes
  itself): the check the table's comment missed.  With it the C suites
  verify after every pass at -O1, -O2 and -O3 on both targets.
- `vtest vir-shape` and `src/test/vir-shape/`: a C test per row whose
  VIR after `canon` shows the row's effect (CHECK, CHECK-NEXT, CHECK-NOT,
  COUNT); the harness runs each with the verifier after every pass and
  fails a test whose checks still hold with its row left out.  In CI.
- `src/scripts/vir-coverage.py`: line coverage of `src/codegen/vir/` over the
  suites' TUs (-O1..-O3, both targets) and the shape tests; `--lines F`
  lists a file's lines no input reaches, the list each port starts from.

Per row (leave-one-out: `vcc-ctests.py` all suites on arm64 under qemu and
`vcc-x86.py` natively, -O2 and -O3, with `-fvir-passes=-ROW,verify`; TUs:
of the suites' 2,352, how many change VIR after `canon` with the row left
out, arm64/x86-64 at -O2; coverage: lines run of the row's file):

| Row | Status | TUs changed | Shape test | Coverage |
|---|---|---|---|---|
| promote | bug found, fixed (with promote-again) | 206/256 | promote.c | slot-promotion.cpp 92.6% |
| trivial | clean | 1577/1993 | trivial.c | block-parameters.cpp 96.2% |
| dead-params | clean | 9/10 | dead-params.c (P3: on VIR, `.vir` tests in `src/test/vir/pass/dead-params`) | (block-parameters.cpp) |
| unroll | clean; on VIR (P6); unroll-converted covers for it | 34/49 | unroll.c | unroll.cpp 95.4% |
| simplify | clean | 1485/1921 | simplify.c | rules.cpp 96.9%, simplify.cpp 97.4%, value-numbering.cpp 99.1%, load-forwarding.cpp 98.6% |
| aggregate-copy | clean | 64/78 | aggregate-copy.c | aggregate-copy.cpp 96.8% |
| vector-elements | clean | 42/45 | vector-elements.c | vector-from-elements.cpp 94.5% |
| slot-address-loads | clean | 4/7 | slot-address-loads.c | load-of-slot-address.cpp 91.9% |
| promote-again | bug found, fixed; hidden dependency found, fixed | 233/275 | promote-again.c | (slot-promotion.cpp) |
| trivial-again | clean | 25/37 | trivial-again.c | (block-parameters.cpp) |
| dead-params-again | clean | 4/4 | dead-params-again.c (P3: removed, the VIR row covers it) | (block-parameters.cpp) |
| simplify-again | clean | 128/162 | simplify-again.c | (simplify) |
| condition-merge | hid promote-again's bug | 291/334 | condition-merge.c | condition-merge.cpp 90.4% |
| simplify-merged | clean | 38/52 | simplify-merged.c | (simplify) |
| if-conversion | clean; on VIR (P3) | 437/446 | vir/pass/if-conversion | if-conversion.cpp 98.2% |
| unroll-converted | clean; on VIR (P6) | 19/29 | vir/pass/unroll | (unroll.cpp) |
| simplify-unrolled | clean | 19/29 | simplify-unrolled.c | (simplify) |
| vectorize (-O3) | clean | 120/181 at -O3 | vectorize.c (on VIR: `.vir` tests in `src/test/vir/pass/vectorize`) | vectorize.cpp 88.4%, loop-constants.cpp 97.0% |
| join-blocks | clean | 1734/2161 | join-blocks.c (P3: on VIR, `.vir` tests in `src/test/vir/pass/join-blocks`) | cfg.cpp 93.2% |
| address-clone (x86-64) | clean | 0/85 | address-clone.c (on VIR: `.vir` tests in `src/test/vir/pass/address-clone`) | address-clone.cpp 100% |
| carry-placement | clean | 13/18 | carry-placement.c (on VIR: `.vir` tests in `src/test/vir/pass/carry-placement`) | carry-placement.cpp 93.0% |
| shift-counts (on VIR) | clean | 46/60 | shift-counts.c | shift-counts.cpp 95.0% |

Bugs found, each fixed with a test that fails without the fix:
- **promote-again: a use before its definition.**  A narrow store into a
  field that promotion keeps mixed, with an i64 value: one loop put the
  value's truncation right after the store, the next put the merge into
  the field's value (`ext`, `and`, `or`) right after the store too, so
  before the truncation it reads.  condition-merge's reordering hid it;
  with condition-merge or promote left out, to-vir failed ("a value used
  before its definition": gcc-torture 930123-1, 20040709-1/2/3).  The
  merge now goes after the conversion.  Test:
  `vir-shape/promote-mixed-narrow-store.c` (the verifier rejects the
  function without the fix).
- **A slot address no lowering places.**  The simplifier folds
  `ptradd ($s+k2), k` into `$s+(k2+k)`; an index out of range on a path
  never taken (`arr[0xdeadbeefbeefdead]`) gave an offset x86-64's lowering
  refuses, so `-O2` refused valid C ("a symbol or slot address beyond the
  32-bit range"; gcc-torture pr94734 with promote-again left out, which
  otherwise removed the slot).  Computing such an address is undefined
  (C 6.5.6), so to-vir writes it as the slot's own address; the fold stays,
  so promotion still removes such slots.  Test:
  `vcc/slot_offset_out_of_range.c` (refused by the base at -O2 on x86-64).

Differential runs (`src/scripts/vcc-csmith.py`, x86-64, against clang -O0/-O2
and a UBSan build, every pass verified): csmith -O2 60 programs (53 pass,
7 skipped by the reference), csmith -O3 40 (32 pass, 8 skipped), yarpgen
-O3 30 (30 pass); and with each row left out in turn, 12 programs (6
csmith, 6 yarpgen, -O3) per row: 264 runs, all pass.  The suites with
`-fvir-passes=verify -fvir-verify`: arm64 2306/2306 at -O0..-O3, x86-64
2296/2296 at -O1..-O3 (at -O0, 5 tests that expect folding fail as they did
before: the direct emitter, not V0's).

Identity: `vcc-same.py` against the base, all modes: only 930123-1 (one
`mov` fewer, arm64 -O2/-O3) and the new test differ.

Hidden dependencies: none left.  No row is needed for correctness: with
any one row left out every suite test passes on both targets at -O2 and
-O3 and every function verifies after every pass.  Rows that cover for one
another (a test must leave the other out to see its row): unroll and
unroll-converted; promote and promote-again.

Seen on the way, left for the ports: x86-64 keeps `ptradd @sym, 0` in
some functions (pr53160), which the simplifier's `k == 0` rule should
have removed; `rules.cpp` holds x86 mnemonics (P4).

### P0 The bridge: run VIR passes in the compiler

The pipeline runs a list of registry passes between `canon` and the
lowering (`codegen/vir/pipeline.cpp`), timed and named in
`-fvir-passes=` like the builder's rows; `src/scripts/vir-passes.py` reports both.
Empty list at first: output identical.  Also `-fvir-dump-after=NAME` writes
the function as `.vir`, so a miscompile becomes a `virtest` case.

Done when: a test pass in the list shows in `-fvir-passes=time`, and a
dumped function round-trips through `virtest`.

Status (2026-12-07): done.  The table already ran a registry pass on any
row with a `vir` entry (`virbuild_pass_vir_run`); P0 adds the first such
row after `canon`: `compact`, off unless asked for (`+compact`), the
bridge's own test (`-fvir-passes=+compact,time` prints
`pass=compact runs=1 ... changes=0`).  The table's limit went from 32 rows
to 63.  `-fvir-dump-after=PASS[@F]` prints each function after PASS
(`canon` or a later row) as a unit of its own: symbol references become
`extern`s by their C names (`string.N`, `label.N`, ... for the rest),
signatures `sig`s, asm statements `asm` declarations
(`vir::print_function_unit`).  Units with inline asm carry `; VERIFY: no`:
the compiler's asm descriptors are SPEC 8.6's second paragraph, which rule
A4 does not read.  `vtest vir-roundtrip` (CI: arm64 and x86-64) dumps every
function of the C suites (with `vcc-ctests.py`'s flags) and reads it back
with `virtest`: 20,715 functions on arm64 and 21,153 on x86-64, at -O1,
-O2 and -O3, all read back.  Symbols carry the assembler's names
(`codegen_reference_name_append`: `@abort`, `@.L.str.1`).  Found on the way and fixed:
- an empty record argument on x86-64 is a register group of no pieces,
  which the verifier accepts but the text form could not write (printed as
  nothing): it is now `empty` (SPEC 11.4's grammar; `test/vir/ops-empty-group.vir`);
- any `-fvir-passes=` item (`verify`, `time`) made `-O1` run the `-O2`
  rows, so a verifier run "at -O1" checked -O2's pipeline; `-O1` now runs
  its required rows alone whatever the items say, and a row off by default
  no longer takes every function down the instrumented path.

Validation: `src/scripts/vcc-same.py` against the base (HEAD before the change):
35,215 of 35,235 outputs identical over c0-c3, s2, s3, d2, ds, x0-x3 (x1 and x3
new), xc; the 20 others are `-E` line markers naming the resource
directory of the other tree.  `src/scripts/vcc-ctests.py` all suites at -O1, -O2
and -O3 with `-fvir-passes=verify -fvir-verify`: 2305/2305.  Compile time:
the default pipeline runs no new pass (the `compact` row is skipped by its
bit), nothing to record.

### P1 `virrun`: an interpreter for VIR

`virtest --equiv` is reserved and unimplemented (`virtest.cpp:21`).  A
reference interpreter (integers, floats, memory as a byte map, calls to
stubs) lets every port check before/after on random inputs, and is the
oracle for fuzzing one pass (R5).  Small and slow on purpose.

Done when: `virtest --equiv --passes=X` runs the suites' dumped functions
before and after X and reports any difference.

Status (2026-12-07): done.
- `src/vir/interpret.cpp` (`vir::run`, `include/vir/interpret.h`): one
  function on given or seeded arguments; integers, floats, vectors of 128
  bits, slots and `alloca` areas as bounded objects, everything else as
  outside memory read from the seed, calls to stubs.  The log (calls,
  volatile accesses, `ret`, bytes written outside the frame) is what two runs
  compare.  SPEC-vir.md 13.10 lists what it does and does not model.
- `virtest --equiv [--passes P] [--seeds N] FILE...` runs each function on N
  seeds (default 4) before and after P (default `compact`): equal, differs
  (an error), UB before (not a difference, 13.9), unsupported, timeout.
  `virtest --run [--args ...]` prints a log; `; RUN:` and `; EQUIV:` in a
  `.vir` test do the same per file (SPEC 17.1).  `vtest vir-roundtrip` (arm64 dumps) and `vtest vir-roundtrip-x86` run it over the suites' dumps (before and after `compact,redundant-extensions`), in CI for both targets.
- Tests: `src/test/vir/interpret/` (integer arithmetic and every UB flag,
  floats with NaN and the conversions' ranges, memory, control flow and
  calls, vectors, an `EQUIV:` case).  Writing them found two bugs in the
  interpreter: `memcpy`'s overlap missed a destination above the source,
  and an access just below `$0` was outside memory, not UB.
- `--equiv --passes compact` over the suites at -O2:

  | | functions | equal | differ | UB before | unsupported | timeout |
  |---|---|---|---|---|---|---|
  | arm64 | 20,715 | 19,424 | 0 | 418 | 470 | 403 |
  | x86-64 | 21,153 | 18,854 | 0 | 382 | 1,514 | 403 |

  UB before is mostly `nsw` overflow on random arguments and string literals
  read as seeded bytes (the dumps declare data symbols `extern`, without
  their items); unsupported on x86-64 is mostly the `x86` instruction (774)
  and `va_start` (196), on arm64 `va_start` and `asm`.  Run time: about 10 s
  per target at -j 6 for both sides on 4 seeds.
- Validation (`vtest vir-run-check`): every global function of the suites
  that the interpreter runs without outside memory, calls, address
  arithmetic it chose or unwritten frame bytes, with scalar arguments and
  result, is called natively with the same 4 argument sets (each call in its
  own process).  0 differ:

  | | -O1 | -O2 | -O3 |
  |---|---|---|---|
  | x86-64 (native) | 7,763 calls | 7,832 | 7,832 |
  | arm64 (qemu-aarch64) | 7,768 | 7,837 | 7,837 |

  Two rules make it hold.  A NaN's sign and payload are unspecified (7.4.2).
  The arm64 lowering returns a 32-bit result without its extension:
  `ret (ext.4u (trunc x))` becomes `mov x0, x1`, as AAPCS64 lets a C
  function with a 32-bit result.  So a VIR caller of such a function
  (inlining, P8) must not rely on the extension VIR's `ret` says it has.
  The check's first runs also found that the interpreter gave `alloca` areas
  no bounds (fixed: an `alloca` is a bounded object).  CI: `vir-run-check`
  in the x86 job, `vir-run-check` in the arm64 job too.

### P2 The first port: `redundant-extensions`

DESIGN-vir-optimizer section 6, as designed: one analysis (known bits),
operand rewrites only, no CFG edit.  Proves the interface, the tests, and records
its compile time.

Status (2026-12-07): done.
- `vir/known-bits.cpp` (`vir::known_bits_compute`): z and s per integer value
  by the design's transfer table.  The loop rule differs from the design's:
  its optimistic sweeps stopped after one round, because a late parameter
  was compared before its back-edge value was computed (a needed `and` was
  removed in `change-loop-counter.vir`), and pinning every late parameter
  after the budget lost an invariant parameter beside a counter.  Now: up
  to `budget` optimistic sweeps to a fixed point; otherwise the parameters
  still rising are held at "nothing known", more each sweep, until the rest
  settle (a fixed point with those at the top, so sound); then up to
  `budget` descending sweeps take them from their edges again (each reads
  only facts that hold).  The counter gets z = 8 that way.
- `vir/pass/redundant-extensions.cpp`: R1-R3, one renaming sweep, then
  `vir::function_compact`.  R4 is left out: no lowering rule profits from it
  yet (Q5).  A row after `canon`, on from `-O2`, `-fredundant-extensions`
  (a `VirbuildPass::option` names the row's `CC_OPTIMIZATIONS` field).
- Bug found and fixed: `vir::function_compact` kept the constants' order, but
  removing an `and` can move a constant's first use past another's (N1;
  gcc-torture `20000113-1` and four more failed `-fvir-passes=verify`).  It
  now numbers constants by first use (`change-constant-order.vir` fails
  without the fix).
- Tests: 18 units in `src/test/vir/pass/redundant-extensions/` (the design's
  list without `keep-budget`, plus `change-loop-invariant-parameter` and
  `change-constant-order`); the `change-*` ones run in the interpreter before
  and after (`EQUIV`).  `vir-test` 170/170, `--mutate 3000` under ASan
  survived, `vir-shape` 23/23.
- Suites with `-fvir-verify -fvir-passes=verify`: arm64 2306/2306 at `-O2`
  and `-O3`; x86-64 2296/2296 at `-O2` and `-O3`; ABI 50/50; `--cpu
  cortex-a53` 2304/2306, as with the pass off (two SVE tests).
- Byte identity against P1 (`vcc-same.py`): `c0,c1,x0,x1` 9,400/9,400;
  `c2,c3,s3,x2,x3` with `-fno-redundant-extensions` 11,750/11,750.  With
  the pass, 327 of 4,700 `c2,x2` objects change.
- `--equiv redundant-extensions` over the suites' dumps: 0 differ (arm64
  20,715 functions, 19,424 run equal; x86-64 21,153, 18,854).  CI's
  `vir-roundtrip` steps run `--equiv compact,redundant-extensions`.
- `exts` (arm64 record clean-up after VIR, `record-passes.py --off
  -fno-redundant-extensions`): suites 12,975 -> 8,808 (-32 %); SQLite 3.50.4
  amalgamation 1,222 -> 839 (-31 %).  Above the 15 % kill criterion.
  `copies_2` 181 -> 172.  The kernel sample was not measured (no arm64
  kernel tree here).
- Compile time (`vir-passes.py`, suites): 151 M instructions, 1.5 % of
  `@build`, 0.69 % of `@build` + `@lower`; the design aimed for under 0.3 %.
  967 of 21,079 functions change.  Recorded, not gated.
- The whole build of the suites' functions (`vir-passes.py --sets suites`,
  `@build` + `@lower`, the Linux stand-in for `vbench.py`, whose counters
  are macOS's): 21,877 M instructions on P1, 22,006 M with the pass
  (+0.59 %): the pass's 151 M less 24 M the lowering no longer spends.

### P3 The editing layer and the CFG passes

Block splitting, edge redirection and block-parameter edits as one API on
`vir::Function` (DESIGN section 7).  Then port `join-blocks`,
`dead-params`, `condition-merge`, `if-conversion`.

Status (2026-12-07): the editing layer, `join-blocks`, `dead-params`,
`if-conversion` and `condition-merge` done.
- The editing layer (`include/vir/edit.h`, `vir/edit.cpp`, `vir::Editor`), the
  short design Q6 asked for in its header: `vir::canon` already rebuilds a
  function from its block ranges wherever they lie, dropping nops and
  unreachable blocks and moving constants made inside a block to the constant
  region.  So an edit only appends: a block is rebuilt as a new range at the
  end of the array (copies of old instructions, new ones, constants), a new
  block is a new range, a value is replaced through a map, a block is removed
  by not branching to it; `finish` renames every operand through the map and
  runs `canon`.  Source locations follow the copied instruction, or the one a
  new instruction names.  No second array is needed.
- `join-blocks` on VIR (`vir/pass/join-blocks.cpp`), in place of the pre-IR
  row (`cfg.cpp`'s `virbuild_straight_blocks_join` removed), after `canon`.
  The same rules: the target is not the entry, a landing pad or a block with
  parameters, and a function with a label's address is left alone.  In
  canonical order a block's only successor with no other predecessor is the
  next block, so the usual case is done in place: the joining `br` go, the
  ranges grow, the blocks and the later values are renumbered in one sweep
  (no `canon`, no `compact`; the constants cannot move, since such a `br` has
  no arguments).  Non-adjacent joins take the editing layer.  Two bugs of the
  first in-place sweep, both caught by the verifier on the suites: the operand
  iterator reads a `br`'s list length from its target's parameter count and
  a `switch`'s stride from its scrutinee's type, so values are renamed while
  the block array keeps its layout, and block ids after.
- One difference from the pre-IR row: it also refused a block whose label's
  address is taken when the function has no `goto *` (gcc-torture
  `20071220-2`, the inlined `bar`).  There such a label is a `ud2` stub of its
  own after the blocks, nothing branches to the block by address, and VIR
  joins it: one `jmp` fewer.  `vcc-same.py` against P2: 35,225/35,250, the
  differences that file's `s2`, `s3`, `x2`, `x3`, `ds` and 20 `-E` outputs
  of headers whose paths are the build's own (`VCC_INCDIR`), not code.
- Tests: `src/test/vir/pass/join-blocks/` (a chain, a diamond's tail, a loop
  body, a join that is not adjacent, through the editing layer, and the three
  refusals); the `change-*` ones run in the interpreter
  before and after.  The V0 shape test `join-blocks.c` is removed (a ported
  row's test becomes `.vir` tests).  `vir-test` 177/177, `vir-shape` 22/22.
  Suites with `-fvir-passes=verify`: arm64 2306/2306 at `-O2` and `-O3`,
  x86-64 2296/2296 at `-O2` and `-O3`.  `--equiv join-blocks` over the
  suites' dumps: 0 differ on both targets.
- Compile time (`vir-passes.py`, suites): 186 M instructions, 1.8 % of
  `@build`, against the pre-IR row's 36 M (0.4 %): VIR has no linked lists,
  so a changed function (9,817 of 21,079) pays a renumbering sweep.  The
  first version, on the editing layer and `canon` throughout, cost 889 M; the
  in-place sweep and counting edges instead of building the CFG brought it
  here.  What is left would go if `canon`, which already sweeps, did the
  joining itself.
- `dead-params` on VIR (`vir/pass/dead-params.cpp`), one row after `canon`
  and before `join-blocks` (which refuses a block with parameters) in place
  of the pre-IR's `dead-params` and `dead-params-again`.  The same rule: a
  parameter is live when an instruction other than a `br` reads it (used or
  not) or a `br` passes it to a live one; the rest go with their arguments.
  Each block that loses a parameter and each block whose `br` passes to one
  is rebuilt on the editing layer, after each such `br` gets its new
  argument list while the old layout stands.  The pre-IR function stays for
  the landing-pad clean-up at `-O1` (`cfg.cpp`).
- Differences (`vcc-same.py` against `join-blocks`' head: 35,154/35,250,
  of which 66 are the `-E` header paths): 5 files' code, gcc-torture
  `20010403-1`, `20020402-3`, `20041214-1`, `960416-1`, `pr58385`.  The
  pre-IR passes that followed the old rows (the simplifier's dead code,
  `condition-merge`, `if-conversion`) now run while the dead parameter is
  still there: in `20010403-1` the inlined empty `d(f)` leaves `x ? e : 0`
  whose load and diamond survive; elsewhere frame layout and register
  choice move.  SQLite: `.text` +232 bytes of 1.47 MB on x86-64 (0.016 %),
  +208 of 1.25 MB on arm64.  Those passes move onto VIR after this one in
  P3 and P4, which should bring it back; checked again then.
- Tests: `src/test/vir/pass/dead-params/` (a loop header's unread
  parameter, two that feed each other round a loop, a diamond's join, and
  two kept: one feeding a live parameter, one read by an unused
  instruction).  V0's `dead-params.c` and `dead-params-again.c` are removed.
  `vir-test` 183/183, `vir-shape` 20/20.  Suites with
  `-fvir-passes=verify -fvir-verify`: arm64 2306/2306 at `-O2` and `-O3`,
  x86-64 2296/2296 at `-O2` and `-O3`.  `--equiv dead-params` over the
  suites' dumps: 0 differ on both targets.
- Compile time (`vir-passes.py`, suites): 292 M instructions, 2.8 % of
  `@build`, against the two pre-IR rows' 255 M: the liveness sweep reads
  every operand of a function with block parameters (one without returns at
  once).  35 functions change.
- `if-conversion` on VIR (`vir/pass/if-conversion.cpp`), one row after
  `canon`, before `unroll-converted` (it fed it on the pre-IR).  The same rule: a brif whose arms are empty or hold at most
  two cheap instructions each, meeting in J, becomes up to eight selects (a
  1/0 choice the condition or its compare with zero), the arms' instructions
  moved up; arm64 keeps a branch whose every value keeps or replaces a block
  parameter.  On VIR a triangle into a J with parameters is a diamond with an
  empty arm (rule C4), and an arm's values for J are its br's arguments.  The
  pre-IR row's `VirbuildPassFlagThenTrivial` is the pass's second round: a
  parameter whose arguments are all one value is it, and a brif to an edge
  block whose target lost every parameter goes to the target (split, after
  it on the pre-IR, made no such block).
- A bug fixed: a hoisted arm instruction kept `nsw`/`nuw`/`exact`, which
  are undefined behaviour on the way the arm did not run (`--equiv` found two:
  ifcvt-diamond-1.c's `diamond2`, vir_join_dup.c's `onearm`).  They go, as
  LLVM drops them when it speculates.
- Differences (`vcc-same.py` against unroll-converted's head: 34,917/35,355,
  59 files besides the `-E` paths), two kinds, both fewer instructions: VIR's
  constants are one value each, so a select of the same constant twice (
  `select c, 793, 793`) is no select, and an arm's expression on a constant
  is b's; and the arm's reuse of what b computed (an `ext`, the load its
  condition read) now applies where the pre-IR's arm or block lists, which
  held forwarded instructions, were over its limits (16 and 64).
- Tests: `src/test/vir/pass/if-conversion/` (a diamond, an arm hoisted
  without nsw, a 1/0 choice, an arm's reload reading b's load; kept: an arm
  that stores, arm64's search loop); V0's `if-conversion.c` is removed;
  `vir-shape.py` gains `// AFTER: ROW`, so `condition-merge.c` and
  `slot-address-loads.c`, whose selects if-conversion makes, check after it.
  `vir-test` 218/218, `vir-shape` 14/14.  Suites with `-fvir-verify
  -fvir-check`: arm64 2313/2313 at `-O1` to `-O3`, x86-64 2303/2303 at `-O2`
  and `-O3`.  `--equiv if-conversion` after canon: 0 differ on both targets.
- Compile time (`vir-passes.py`, suites): 689 M instructions against the
  pre-IR row's 96 M, nearly all `canon` after the edits (twice when a
  parameter becomes trivial); P10's.
- `condition-merge` on VIR (`vir/pass/condition-merge.cpp`), the first row
  after `canon`, then `simplify-merged` (the VIR simplifier, when it
  changed something) and `if-conversion`; the pre-IR's `condition-merge.cpp`
  and `if-conversion.cpp` and its `ThenTrivial` flag are gone.  The same
  three steps: a brif on a constant or a slot address becomes a br; a block
  with one parameter that only tests it is threaded from each predecessor
  that passes a constant; then, in rounds, `brif c1, S, O` whose S is
  alone behind it and ends in `brif c2` with one way to O joins c2 into b
  (`and`/`or`, `-fvir-ccmp`).  On VIR the ways to O are edge blocks, so O is
  the block behind them, and their arguments must agree.  Threading to an
  edge block that passes arguments targets the edge block (the pre-IR's
  split made one block per edge and arguments, shared by every threaded
  predecessor); without arguments, the block behind it.  After threading the
  blocks go in reverse postorder (`vir::blocks_reverse_postorder`, as the
  pre-IR ordered them again); trivial parameters then go
  (`vir::parameters_trivial_remove`, `vir/pass/trivial-parameters.cpp`, now
  shared with `if-conversion`; a brif whose two edges reach one block
  is a br).
- The VIR simplifier folds a brif on a constant into a br
  (`simplify-merged`, which ran after the pre-IR's threading, left
  `brif 1` that nothing removed).
- Differences (`vcc-same.py` against if-conversion's head: 34,894/35,355,
  66 files besides the `-E` paths): arm64 `-O2` over the 46 changed files
  38,562 instructions against 39,285, 37 fewer, 5 the same, 5 more (by 1
  to 3: 20020503-1, 990804-1, pr34415, pr86231, goto_into, a loop's blocks
  in reverse postorder after threading where the pre-IR kept its order).
  Fewer: the VIR simplifier on `simplify-merged` (constants merged, the
  folded branches of 87_dead_code and loop-13 gone).
- Tests: `src/test/vir/pass/condition-merge/` (a join into `or`, a fold, a
  thread; kept: a store before the second test) and
  `pass/simplify/change-constant-branch.vir`.  `vir-shape`'s
  `simplify-merged.c`, `simplify.c` check after `simplify-merged` (the
  folds their rows enable finish there now); `trivial-again.c` checks at
  `canon` that main compares no constant result.  `vir-test` 223/223,
  `vir-shape` 14/14, `cxx-run` 10124/10124.  Suites with `-fvir-verify
  -fvir-check`: arm64 2313/2313 at `-O0` to `-O3`, x86-64 2303/2303 at
  `-O2` and `-O3`.  `--equiv condition-merge` and `--equiv simplify` after
  canon: 0 differ on both targets.
- Compile time (`vir-passes.py`, suites): 502 M instructions against the
  pre-IR row's 239 M (`simplify-merged` 136 M against 174 M), mostly `canon`
  in the 454 functions it changes (after the fold, the reverse postorder and
  the parameters); a scan of the terminators skips the use counts where no
  brif could change.

### P4 The simplifier and value numbering

`rules.cpp` and `value-numbering.cpp` become `simplify` and `gvn` on VIR.
Numbering goes across blocks (dominator scope) for both targets; the x86
mnemonic strings leave the shared rules for the x86 lowering.  After P4
both targets run the same optimizer.

Status (2026-12-07): the simplifier is on VIR as one pass, `simplify`
(`vir/pass/simplify.cpp`, with `simplify/rules.cpp`,
`simplify/value-numbering.cpp`, `simplify/load-forwarding.cpp` and their
`simplify-internal.h`), a port of the pre-IR's four files as they are
(identical first; `gvn` and the x86 rules' move come after).  Its first row
is `simplify-unrolled`, after `canon`: the back-to-front order reached it
behind `vectorize`, and `unroll-converted`, `if-conversion` and
`condition-merge` can only follow it onto VIR.  The other simplify rows stay
on the pre-IR files until their passes move.
- The pre-IR's state is the pass's own: a list per block (the order can
  change: reassociation moves a load, each access may get its own ptradd),
  a replacement per value, instructions rewritten in place, new constants
  appended with no block (one value per constant, through the pass's own
  table seeded with the function's).  It is committed on the editing layer:
  replaced and dead values become nops, blocks whose list changed are
  rebuilt from it, new constants go in the entry block for canon.
- What VIR does not hold is asked of the compiler through
  `vir::SimplifyHost` in the pass context: which C library function a
  callee is (strlen, strcpy; memcmp with its standard prototype), a string
  literal's bytes, the x86 operators' codes.  Without it (virtest) those
  rules do not apply.
- The row runs only when `unroll-converted` changed something, as before:
  the rows between (split, slot-uses, to-vir, shift-counts, canon) are
  `VirbuildPassFlagPassesLast`, so the condition still asks about
  `unroll-converted`.  A VIR row may be named after its pass with a suffix.
- Byte-identical: `vcc-same.py` against vectorize's head 35,230/35,250, the
  20 others the `-E` header paths.  It runs on the 9 functions of the
  suites `unroll-converted` changes, and changes all 9.
- Tests: `src/test/vir/pass/simplify/` (constants folded, a sum numbered, a
  store's value for a load, a dominator's load across blocks, an access's
  own ptradd; kept: a store between the loads, volatile loads); V0's
  `simplify-unrolled.c` is removed (it checks after canon, before the row).
  `vir-test` 209/209, `vir-shape` 16/16.  Suites with `-fvir-passes=verify
  -fvir-verify -fvir-check`: arm64 2306/2306 at `-O0` to `-O3`, x86-64
  2296/2296 at `-O2` and `-O3`.  `--equiv simplify` on every suite
  function after the whole pipeline: 0 differ on both targets.
- Compile time (`vir-passes.py --sets suites`): 13.7 M instructions against
  the pre-IR row's 10.0 M.
- zlib's rules from the unpushed `vir-tbaa` branch, redone here and not in the pre-IR copies
  (branch `vir-simplify-zlib`; each has `.vir` tests under `pass/simplify` or
  `pass/address-clone` and a run-time test in `src/test/vcc` that fails with the rule broken):
  `(x + c1) + c2` is `x + (c1 + c2)` (nsw/nuw kept only when `c1 + c2` does not overflow itself;
  `add_chain_index.c`) and `address-clone` splits `ptradd(base, [mul(]ext.4s(x +- c)[, 2|4|8)])`
  into the indexed part and a displacement (the accesses of one address in a block share the
  indexed part); a store of `x & mask` with every stored bit in the mask stores `x`
  (`store_masked_value.c`); on x86-64 a zero extension to i64 of an i32 whose extension to i32 is
  numbered widens that (`ext_widen_shared.c`); far loads are forwarded along the blocks between
  the two accesses only (writers of a sibling branch do not count) and a plain store is a far
  entry as a load is (`far_load_paths.c`).  Since only `simplify-unrolled` runs the VIR
  simplifier, the run-time tests put each rule in a function with an unrolled loop.  Not done:
  the alias tag in `bytes_are_unwritten` (needs `vir-alias-tag`'s walker commit, PR #1047), and
  the pre-IR's row reorder (`e2304effc`) and its `Sub` in the cross-block index arithmetic.
- `trivial-again` and `simplify-again` on VIR: rows after `canon`, before
  `condition-merge`, still only when `promote-again` changed something
  (the rows between are `PassesLast`).  `trivial-again` runs
  `vir::parameters_trivial_remove` (registry name `trivial`).  The
  simplifier now repeats, at most `ctx->budget` rounds, while a brif on a
  constant folds: the parameters that fold makes trivial are constants the
  next round folds (20050125-1: `icmp.eq 7, 7` was left).  The first
  `simplify` row waits for `aggregate-copy`, `vector-elements` and
  `slot-address-loads`, which run after it on the pre-IR.
  Differences (`vcc-same.py` against condition-merge's head: 35,195/35,355,
  19 files): 12,388 instructions against 12,504 over them (both targets'
  `-O2`), smaller in all but 20180921-1 (+17/+20, the same VIR laid out in
  another block order).  Tests: vir-shape's `simplify-again.c` and
  `trivial-again.c` check after their rows; `simplify.c` after
  `if-conversion` (`simplify-merged` does not run for `bar`).  `vir-test`
  227/227, `vir-shape` 14/14, `cxx-run` 10124; suites with `-fvir-verify
  -fvir-check` arm64 `-O0` to `-O3`, x86-64 `-O2`/`-O3`; `--equiv
  trivial,simplify`: 0 differ on both targets.  Compile time: 137 M
  instructions against the pre-IR rows' 70 M.

- The first `simplify` row on VIR (2026-12-07): the row runs after `canon`, before
  `aggregate-copy`, and the pre-IR simplifier is gone (`codegen/vir/rules.cpp`,
  `value-numbering.cpp`, `load-forwarding.cpp`; `simplify.cpp` keeps only the host, and the
  two constant helpers `unroll` and slot promotion still use are `constants.cpp`).  Every
  simplify row now runs the VIR pass.  What it took:
  - `vir::Editor::finish` built its CFG before renaming, and a `switch`'s targets are read at
    its scrutinee's type: a scrutinee the simplifier replaced (a nop) hid them, so no block
    after the entry was renamed (T2, C3; gcc/pr58574, pr80421, vir_break_dup,
    vir_switch_leaf).  Own PR, #1071 (`pass/simplify/change-switch-scrutinee.vir`).
  - A load's entry (value numbering's and the far table's) is keyed by its bytes, not its
    type: an i32 and an i64 load of the same width and sign find each other and the value
    found is retyped.  A rule widens a numbered `load.4u` in place when its `ext.4u` is
    reached, and narrows a `load.4s` whose only use truncates it; after either the next
    load of the same bytes missed (bit-field updates, 20040629-1: one reload of the word per
    field).  An i32 load of all four bytes still holds them whatever extension its entry was
    made with (`change-load-widened-in-place.vir`, `change-load-narrowed-in-place.vir`;
    `keep-stale-entry-in-sibling.vir` now forwards, correctly).
  - The far loads skip a store of another alias tag (`-fstrict-aliasing`, as the pre-IR's
    did by alias class; vir-shape's `strict-aliasing-forwarding.c` checks after the row).
  - `shift-counts` moves to one row after `increment-sink` (before `compact` and
    `redundant-extensions`, with its own canon; it does not run after each simplify row): it
    ran before the VIR simplifier, whose rules want a count of the shifted value's type and
    make the conversion again (`vector-scalar.c`, `vector-halves.c`).
  - virtest's interpreter logs a volatile integer store at the store's width: the
    simplifier stores an i64 where the source stored its truncation, the same bytes
    (wasm_frame_flow's `wf_volatile` and 44 more "differ" under `--equiv simplify`).
  - vir-shape's `simplify-merged.c` gets an input the first row cannot fold (gcc's
    pr104839: the comparison of a constant the merge leaves); `shift-counts.c` checks after
    its row.
- Differences (`vcc-same.py` against #1070's head e7d8d39de: 34,642/35,550; the `-E`
  modes' 20 are header paths): arm64 `-O2` 55 files smaller, 5 larger, 344,738 instructions
  against 344,458; x86-64 `-O2` 82 smaller, 22 larger, 453,549 against 452,969 (`-O3`
  alike).  The larger ones: pr94734 (+17/+13) and slot_offset_out_of_range (+6), a store
  far outside its slot on a path that is UB if taken, which the pre-IR simplifier dropped;
  vector-by-value (x86-64 +34), `f8`'s check loop unrolled and its float arithmetic folded
  to constants (straight-line compares instead of a loop of conversions and multiplies);
  pr92904 (x86-64 +35, arm64 -95), `main`'s spills around its `va_arg` bookkeeping;
  builtin-bitops-1 (x86-64 `-O3` +48) and int128_vir_abi (+11), other block layouts.
- Suites with `-fvir-verify -fvir-check`: arm64 2371/2371 at `-O0` to `-O3`, x86-64
  2361/2361; `cxx-run` 10128; `vir-test` 330/330; `vir-shape` 18/18; `--equiv simplify` on
  every suite function: 0 differ on both targets; `vir-run-check` 7986 calls, 0 differ.
- Compile time (`vir-passes.py -n 200`): the `simplify` row 2,520 M instructions against
  the pre-IR row's 1,554 M; @build 13,372 M against 12,217 M (+9.5 %).  For P10.

### P5 One memory pass

The eight forwarding/dead-store mechanisms become one pass with one alias
oracle (`src/vir/alias.cpp`: base + offset + size, slot escape, type-based
only if clang does it at the level).  Remove the others one PR at a time,
each identical or shown better on the suites, SQLite and the kernel
sample.  The walker's known values and arm64's record pass go last.

Status (2026-12-07): `promote-again` on VIR, the first piece.
- The rules in one place: `include/vir/alias.h`, `vir/alias.cpp`: an
  access's slot range (a load, store or zero memset whose address is a
  `slotaddr`), `overlap`/`covers`, and the escape rule (a slot's address
  used as anything but such an address: stricter than SPEC 6.4's exposed
  set, a memcpy or a non-zero memset escapes too).  #1047's alias tags do
  not apply to a slot's own accesses (the address names the object); they
  come in with forwarding through pointers.
- `vir/pass/slot-promotion.cpp` (registry `promote`): the pre-IR's field
  rules (volatile, overlaps, memsets whole or not at all, a pointer and its
  integer as one i64 field, mixed fields with the narrow store merged,
  one conversion per load, landing pads); then per field, liveness from the
  loads that come before any store in their block, parameters at the
  iterated dominance frontier of the stores where the field is live, and
  every block rebuilt in dominator preorder on the editing layer.  An edge
  from a brif, switch or invoke to a block that gets a parameter goes
  through a new edge block (C4); a block reached by an indirect branch, a
  pad or the entry takes none (the slot stays).  After edge blocks the
  blocks are ordered again in reverse postorder, as the pre-IR was.
- The row `promote-again` moves after `canon`, before `trivial-again` and
  `simplify-again` (still conditioned on it).  Its builder side
  (`virbuild_pass_slots_drop_unused`) drops the VIR slots no `slotaddr`
  names and renumbers the others, so frames are as before.
- New slot flag `pinned` (SPEC 6.4a): `-O0`'s locals and those of a function
  calling `__builtin_setjmp`, which the pre-IR knew as `is_pinned`; to-vir
  sets it, the printer and parser know it (vcc/builtin_setjmp_arm64 failed
  without it).
- `trivial-again` (`trivial-parameters.cpp`) also makes a brif a br when
  both ways lead to one block through blocks of nothing but a br without
  arguments: the stores promotion removed were all those blocks held (the
  pre-IR promoted before it split edges, and the Braun construction left
  loop-carried parameters that made them edge blocks of trivial ones).
- Differences (`vcc-same.py` against simplify-again's head: 35,224/35,355;
  12 of the rest the `-E` header paths): 17 files, all but two smaller
  (pr94734 191 -> 185 arm64, 191 -> 179 x86-64; pr85169 48 -> 40;
  and_zero_fold 15 -> 10; vir_bitint_big_ops x86-64 28,573 -> 28,539).
  Larger: x86-64 stdc_rotate_widths 9,095 -> 9,112 and pr49218 34 -> 36
  arm64, 46 -> 47 x86-64: the same values, parameters in another order (by
  field, where Braun's were by first read) and so other registers.
- Tests: `src/test/vir/pass/promote/` (a loop counter, a join, a brif
  join through edge blocks, a zero memset, a pointer as an integer, a mixed
  field, a read before any write; kept: an escape to a call, a volatile
  access, a partial overlap, a partial memset, a pinned slot; and an
  address stored to another slot: that one promoted, the first kept).
  vir-shape's promote tests check after `promote-again`; `trivial-again.c`
  is new (the branch around a removed store).  `vir-test` 240/240,
  `vir-shape` 14/14; suites with `-fvir-verify -fvir-check` arm64 2313/2313
  at `-O0` to `-O3`; `--equiv promote,trivial,simplify` (arm64) and
  `--equiv promote` (x86-64) after canon: 0 differ.
- Compile time (`vir-passes.py`, suites): `promote-again` 366 M
  instructions against the pre-IR row's 182 M (the per-instruction and
  per-block arrays are cleared for every function; P10).

Status (2026-12-07): `dead-stores` on VIR, the second piece.
- `vir/pass/dead-stores.cpp` (registry `dead-stores`, row after `canon`,
  required): a non-volatile store to a slot that is not pinned, does not
  escape (alias.h's rule) and that no load or memcpy reads is removed.  It
  replaces to-vir's rule on the pre-IR (`slot_uses_compute`, the slot's
  `used` field), which kept any store to a slot the walker had marked
  exposed.  Promotion's dead stores and lifetime memsets stay in to-vir.
- Differences (`vcc-same.py` against #1081's head): 288 outputs over the
  suites, every one stores removed and frames smaller, at `-O0`/`-O1` mostly
  (a call's record result stored to a temporary nothing reads, as
  gcc-torture 20000917-1: `sub sp, #48` -> `#32`, two stores gone; that
  slot is not a named local, so -O0's rule above holds).
- Tests: `src/test/vir/pass/dead-stores/` (change: an unread slot's stores;
  keep: read, escaped to a call, pinned, volatile).  Suites with
  `-fvir-verify -fvir-check` arm64 2371/2371 at `-O0` to `-O3`, x86-64
  2361/2361 at `-O2`; `vir-test` 340/340.
- Compile time (`vir-passes.py -n 200`): 181 M instructions, 0.8% of the
  builder.
- P5's validation row: `vir-dump.py --equiv dead-stores` at `-O0` and `-O2`,
  arm64 and x86-64: 0 differ (about 21,000 functions each).  Mutation of the
  pass's rules, each weakened in turn (volatile, escape, read, pinned): every
  one fails a `dead-stores` test.  Stockfish (avx2) at `-O0` and `-O2`: bench
  nodes as clang++'s.  Not run here: SQLite's TCL tests and PostgreSQL's
  harness need macOS (Homebrew Tcl, meson); SQLite for win64 stops earlier,
  in libvccrt's x87 `long double` helpers that VIR does not compile (not this
  change).

Status (2026-12-08): `slot-forwarding` on VIR, the third piece: the builder's
store table retired.
- `vir/pass/slot-forwarding.cpp` (registry `slot-forwarding`, row after
  `canon`, before `dead-stores`, required): one sweep in block order with a
  table of (slot range, stored value); a block with one earlier predecessor
  starts from that predecessor's table.  A store enters its range (not
  volatile, slot not pinned) and drops what it overlaps; a memset or volatile
  store drops what it overlaps; any other writer (call, store through a
  pointer, atomic, asm, barrier) drops only escaping slots' entries.  A load
  of exactly an entry's bytes becomes its value in place: itself, trunc, ext,
  bitcast (integer and float of one size), p2i of a stored pointer, or the
  pointer itself when the load only feeds call arguments; a pointer read as a
  double gets p2i and a bitcast through the editing layer.  A p2i only feeding
  call arguments is its pointer (the walker's call words are i64).
- Gone from the builder: `VirbuildStoreEntry`, `store_table_clear` and its 25
  call sites, the forwarding in `virbuild_load` and in the call-word loads,
  the slot's `loads` counter.
- With it: the simplifier folds `trunc(or(and x, K), y)` with K's low half
  zero to `trunc y` (the pre-IR promotion's field merge, pr41239's fn1, which
  the table used to hide).  The interpreter logs a pointer call argument as
  i64 (the callee's word either way) and counts a non-pointer load of bytes a
  pointer was stored to as reading an address (as p2i), so vir-run-check skips
  pr71626's foo, which returns its own address.
- Bug found while porting: the sweep must rename an instruction's operands
  before reading its size (a vector store whose value was a replaced load read
  as 4 bytes; ext_vector at x86-64 -O1 printed stale elements):
  `change-vector-store-after-forward.vir`.
- Differences (`vcc-same.py` against #1082's head): 4,486 of 35,550 outputs.
  Instructions in the changed files, arm64: -O0 766,381 -> 757,222 (279
  smaller, 18 larger), -O1 522,800 -> 508,414 (441/24), -O2 366,888 ->
  366,562 (53/13); x86-64: -O0 1,058,891 -> 1,009,357, -O1 1,211,688 ->
  1,141,696, -O2 621,481 -> 619,932.  Smaller: forwarding now crosses calls
  for slots that do not escape and follows single predecessors without the
  walker's clears at labels.  Larger: a value kept across a call lives in a
  callee-saved register instead of being reloaded (pr88739), and
  20040709-1/2/3's bit-field merges (+37/+43 of ~9,000).
- Tests: `src/test/vir/pass/slot-forwarding/` (conversions, a single
  predecessor across a call, pointers, the vector store; kept: an escape to a
  call, a partial overlap, pinned, volatile, a join, a wider load, a memset,
  a volatile store), `simplify/change-trunc-high-mask.vir`.  Mutation: each of
  eight rules weakened (escape, store overlap, other overlap, pinned, volatile,
  single predecessor, operands first, exact size) fails a test.  Suites with
  `-fvir-verify -fvir-check` arm64 and x86-64 at `-O0` to `-O3` (x86-64 -O0's
  five failures are -O2-only tests forced to -O0, the same on the base);
  `--equiv slot-forwarding` at -O0..-O3 on both targets: 0 differ;
  `vir-run-check` 0 differ on both; Stockfish avx2 -O0/-O2 nodes as clang++'s.
- Compile time (`vir-passes.py -n 200`): 419 M instructions, 1.8% of the
  builder (1,164 M before skipping functions with no slot load or pointer
  word and renaming only after the first replacement).

Status (2026-12-08): the pre-IR promotion retired, the fourth piece.
- The row `promote` runs `vir/pass/slot-promotion.cpp` on VIR right after
  `canon` (`-O2` and up, as the pre-IR row), followed by `trivial-promoted`
  (`trivial-parameters.cpp`, when promotion changed something), then
  `slot-forwarding` (which turns promotion's p2i of a pointer field that only
  feeds call arguments back into the pointer) and `dead-stores`.
- Removed: `codegen/vir/slot-promotion.cpp` (755 lines: the pre-IR field
  rules, mixed carriers, memsets, insertion), the slot's `is_promoted`, the
  builder's `promoted_count`, `virbuild_promote_store_is_dead` in to-vir and
  the pre-IR checker, `virbuild_preir_insn_insert`.
- `virtest --equiv` counts a function whose run before the passes read bytes
  nothing wrote, and whose log then differs, as "unwritten before", not as a
  difference: promotion gives such a read 0 where the interpreter fills the
  bytes per seed (SPEC 6.1).  The 10 functions per target it covers are
  reads of a missing return value (20000717-1's bar) or of uninitialized
  locals; the aggregate-copy padding case above is one of the same kind.
- Differences (`vcc-same.py` against #1083's head): 254 of 35,550 outputs,
  20 of them `-E` output (the base tree's header paths).  Instructions in the
  changed files: arm64 -O2 5,532 -> 5,492 (7 smaller, 2 larger), -O3 5,552
  -> 5,512; x86-64 -O2 121,885 -> 121,792 (19/7), -O3 95,863 -> 95,769.
- Tests: vir-shape `promote-join.c` (a field written on both sides of a
  branch becomes a block parameter; fails with the row left out); vir-test
  346/346, vir-shape 21/21.  Suites with `-fvir-verify -fvir-check` arm64
  2371/2371 and x86-64 2361/2361 at `-O0` to `-O3`; `--equiv
  promote,trivial` at `-O2`: 0 differ on both targets; vir-run-check 0
  differ; Stockfish avx2 -O2 nodes as clang++'s.  TSVC needs macOS (table
  below).
- Compile time (`vir-passes.py -n 200`): `promote` 1,275 M instructions
  (5.4%) against the pre-IR row's 527 M (2.3%); with `trivial-promoted` 38 M.
  The per-function arrays it clears are P10's.

Status (2026-12-08): far loads on the alias rules, the fifth piece.
- `include/vir/alias.h` gains `may_write(op)` (the one list of what writes
  memory other than through its own address: stores, calls, atomics, asm,
  barriers, va_start/va_arg; slot-forwarding's and the far loads' copies
  removed) and `slot_may_be_written(f, escaped, w, range)`: a slot access
  writes only its range, anything else reaches a slot only when its address
  escapes.
- The simplifier's far loads (`simplify/load-forwarding.cpp`) ask it for a
  load of a slot: a call or a store elsewhere between the two loads no longer
  stops forwarding a slot whose address does not escape.  Loads through
  pointers keep the base + offset rule and the alias tags.
- Differences (`vcc-same.py` against #1084's head): 440 of 35,550 outputs
  (20 `-E` header paths).  Instructions in the changed files: arm64 -O2
  24,783 -> 24,534 (19 smaller, 13 larger), x86-64 -O2 264,279 -> 263,893
  (22/17).  Larger: a value kept across a call in a callee-saved register
  instead of reloaded (bitfield_int128 +29, conversion +13).
- Tests: `simplify/change-far-load-slot-across-call.vir`,
  `keep-far-load-slot-written.vir`; mutation of the oracle (escape always,
  escape never, overlap never) fails one of them each.  Suites with
  `-fvir-verify -fvir-check` arm64 at `-O0` to `-O3`, x86-64 at `-O2` and
  `-O3`; `--equiv simplify` at `-O2` both targets: 0 differ; vir-run-check 0;
  Stockfish nodes as clang++'s.
- Compile time (`vir-passes.py -n 200`): `simplify` 2,485 M -> 2,555 M
  instructions (the escape scan, only for functions with slots).

Status (2026-12-08): value numbering's memory state split, the sixth piece.
- Value numbering (`simplify/value-numbering.cpp`) keys a load or store of
  a slot whose address does not escape by a slot generation of its own; a
  write of such a slot bumps only that one, any other write (a store
  through a pointer, a call, ...) only the shared one.  Both are inherited
  from a single earlier predecessor as before.  A store to a local no
  longer ends what loads through pointers have numbered.
- Differences (`vcc-same.py` against #1085's head): 195 of 35,550 outputs.
  Instructions in the changed files: arm64 -O2 33,581 -> 33,397 (13
  smaller, 0 larger), x86-64 -O2 58,471 -> 58,323 (11 smaller, 2 larger:
  pr111331-3 +1, overflow128 +8, a value kept in a register instead of
  reloaded).
- Tests: `simplify/change-vn-slot-store.vir` (fails on #1085),
  `keep-vn-slot-across-call.vir` (fails with the escape test forced off).
  Suites with `-fvir-verify -fvir-check` arm64 at `-O0` to `-O3`, x86-64
  at `-O2` and `-O3`; `--equiv simplify` at `-O2` on both targets: 0
  differ; vir-run-check 0; Stockfish avx2 -O2 nodes as clang++'s.
- Compile time (`vir-passes.py -n 200`): `simplify` 2,555 M -> 2,574 M.

Status (2026-12-08): the walker's known values removed, the seventh piece.
- `codegen/known-values.cpp` (`a[K]` of a local integer array tracked as a
  constant while walking, carried along forward edges to labels by arm64's
  emitter) is gone, with its state in `CodegenContext`, the per-label value
  sets (`emit.kvs`, 2^18 entries) and the merging in `arch/a64/codegen/`.
  What stays of the labels is a state byte (open, placed, dropped) for the
  internal check of a jump back to a dropped label.  Every `-O1` and up
  function goes through VIR: at `-O2` and up its `promote` row does the
  same (vir-shape `array-constant-elements.c`, which runs at `-O2`); at
  `-O1`, where optional rows do not run, the required `slot-forwarding`
  row gives a load of a stored element that element's value
  (`int a[3] = {4,5,6}; return a[1] + i;` is one add at `-O1`); at `-O0`
  the walker never tracked them.
  Question 2 below is answered by that: nothing is left at `-O1` to keep.
- Differences (`vcc-same.py` against #1086's head): 1 of 35,550 outputs
  besides the `-E` header paths: x86-64 `-O1` `array_constants.c` gains an
  empty label (a block VIR folds where the walker had not made it); same
  instructions.  `__builtin_constant_p(a[K])` answers as before (0; clang
  says 1 at `-O1` and up, a difference that was already there).
- Suites with `-fvir-verify -fvir-check` arm64 and x86-64 at `-O0` to `-O3`
  (x86-64 `-O0`: the 5 known -O2-only failures), vir-test, vir-shape,
  vir-run-check 0, Stockfish nodes as clang++'s.

Status (2026-12-08): dead stores by bytes, toward arm64's record pass.
- arm64's record pass (`arch/a64/codegen/opt.cpp`, `slots`) still changed
  3,103 records at `-O2` on the suites (`record-passes.py`); turned off, 117
  arm64 `-O2` outputs grow (+722 instructions; `-O1` 257, +3,168).  The
  first kind it caught: a record argument stored to a slot of which only
  some bytes are read (gcc-torture 20000419-1: bytes 8..12 of a 12-byte
  `struct foo` stored, never read).
- `dead-stores` now works on bytes: per slot the span its loads read (lowest
  to highest byte), and a store with no byte in it goes.  The span is one
  interval: a store between two loaded ranges stays
  (`keep-bytes-between-loads.vir`).
- Differences (`vcc-same.py` against #1087's head): 361 of 35,550 outputs,
  none larger.  Instructions in the changed files: arm64 `-O0` 2,938 ->
  2,806, `-O1` 48,806 -> 48,674, `-O2` 2,958 -> 2,871; x86-64 (no record
  pass) `-O0` 32,141 -> 30,808, `-O1` 346,594 -> 344,944, `-O2` 44,667 ->
  43,143.  `slots` then changes 1,806 records at `-O2` (4,500 at `-O1`).
- Tests: `dead-stores/change-unread-bytes.vir` (fails on #1087); the overlap
  test mutated off fails it, `keep-bytes-between-loads.vir` and
  `keep-read-escaped-pinned.vir`.  Suites with `-fvir-verify -fvir-check`
  on both targets at `-O0` to `-O3`; `--equiv dead-stores` at `-O0` and
  `-O2` on both: 0 differ; vir-run-check 0; debug-values, debug-info and
  vcc-dwarf as before (the `-O0` stores that go are of bytes nothing reads).
- Compile time (`vir-passes.py -n 200`): `dead-stores` 73 M -> 81 M.

Status (2026-12-08): a zero memset numbered; what arm64's `slots` still does.
- Value numbering (`simplify/value-numbering.cpp`) enters a zero memset of
  1, 2, 4 or 8 bytes as a store of 0 of that width, so a load after it is 0
  (gcc-torture 20000815-1: a bit-field record cleared, then read).
- Differences (`vcc-same.py` against #1089's head): 95 of 35,550 outputs;
  instructions arm64 `-O2` -16 (6 files smaller), x86-64 `-O2` -89 (9), none
  larger.  Tests `simplify/change-vn-zero-memset.vir` (fails on #1089),
  `keep-vn-memset-wider-load.vir` (fails if a memset does not end the
  memory state).  Suites with `-fvir-verify -fvir-check` both targets at
  `-O0` to `-O3`, `--equiv simplify` both targets 0 differ, vir-run-check 0.
  Compile time: `simplify` 2,571 M -> 2,601 M.
- `slots` off after this: 57 arm64 `-O2` outputs larger, +590 instructions
  (from +607).  What is left is outside VIR's slots:
  - the variadic register save area (`va_start`): the prologue stores
    x1-x7 and q0-q7 and the record pass deletes the ones no `va_arg` load
    reads (pr41239 +50, 20030914-2 +33).  The area is the lowering's, not a
    VIR slot; the lowering would need to know which registers `va_arg` can
    reach.
  - a small `memcpy` from a slot expanded by the lowering into word loads
    and stores: a word stored from a register just before is loaded back
    (vector-scalar-operand +84, 20040709-2 +47).  On VIR: forwarding into a
    `memcpy` (split it into word accesses first, `aggregate-copy`).
  Both are needed before `slots` can go; neither is started.

Status (2026-12-08): the save area and the small copies.
- arm64's VIR lowering saves the variadic registers only when the function
  has a `va_start` (#1094): 8 files per mode, `-O0` -183 instructions, `-O1`
  and up the same instructions (`slots` had deleted the stores) in a
  smaller frame.
- `aggregate-copy` splits what its rules leave of a `memcpy` of at most 16
  constant bytes with a slot on one side into word loads (8, 4, 2, 1 bytes)
  and then the stores, so `promote-again` and `simplify-again` see plain
  accesses (a `memcpy` operand counts as an escape).  vcc-same against
  #1094: 589 of 35,550 outputs (none at `-O0` or `-O1`, where the row does
  not run).  Instructions in the changed files: arm64 `-O2` -1,016 (20
  smaller, 14 larger), x86-64 `-O2` -1,547 (27 smaller, 9 larger).  Larger:
  a global source's address made once per piece (+2 to +4); on x86-64 a
  16-byte copy as two 8-byte pairs instead of one `movups` pair (pr93434
  +8).  An 8-byte limit gives -239 / -330, so 16 stays.
- Tests: `aggregate-copy/change-split-small-copy.vir` (fails on #1094),
  `keep-copy-over-16-bytes.vir`; the four `keep-` tests of the removal
  rules now show the split too.  Suites with `-fvir-verify -fvir-check` both
  targets `-O0` to `-O3`; `--equiv aggregate-copy` both targets 0 differ;
  vir-run-check 0; vcc-abi, cxx-run 10,128, Stockfish nodes as clang++'s.
- Compile time (`vir-passes.py -n 200`): `aggregate-copy` 215 M -> 257 M,
  `promote-again` 345 M -> 362 M, `simplify-again` 218 M -> 236 M.
- `slots` (record-passes.py): 1,806 -> 1,376 records at `-O2`.  Off now:
  48 arm64 `-O2` files larger, +367 instructions; the largest are copies
  of more than 16 bytes (vector-scalar-operand +84) and bit-field records
  (20040709-2 +24).

Status (2026-12-08): copies up to 32 bytes on arm64.
- The split takes up to 32 bytes on arm64 and 16 on x86-64 (at 32 there,
  two `movups` pairs become four 8-byte pairs: suites `-O2` +486); each
  piece is loaded and then stored (a memcpy's sides do not overlap), which
  keeps one register live instead of four.
- Differences (`vcc-same.py` against #1096's head): 823 of 35,550 outputs.
  Instructions in the changed files: arm64 `-O2` -1,718 (26 smaller, 10
  larger), Darwin `-O2` -967, x86-64 `-O2` -3 (the piece order).  Larger:
  20041214-1 +37 (a copied `va_list` promoted around a loop, its values
  kept in callee-saved registers), complex-7 +20, pr65427 +14.
- Tests: `aggregate-copy/change-split-32-bytes.vir` (fails on #1096),
  `keep-copy-over-32-bytes.vir`, `keep-split-x86-over-16-bytes.vir` (fails
  with x86-64 at 32).  Suites with `-fvir-verify -fvir-check` both targets
  `-O0` to `-O3`; `--equiv aggregate-copy` both targets 0 differ;
  vir-run-check 0; vcc-abi, cxx-run 10,128, Stockfish nodes as clang++'s.
- Compile time (`vir-passes.py -n 200`): `aggregate-copy` 257 M -> 373 M
  (the rebuilt blocks; for P10).
- `slots`: 1,376 -> 1,111 records at `-O2`; off, 36 arm64 `-O2` files
  larger, +209 instructions, none smaller.

Status (2026-12-08): zero fills in slot-forwarding.
- slot-forwarding enters a zero memset of at most 64 bytes as a zero fill
  (a bit per byte still 0; a store clears its bytes, any other write ends
  it), and a load of bytes it still holds becomes 0 (an iconst in place,
  then `vir::canon`).  Only when the simplifier runs after it
  (`PassContext::simplifies_after`, `-O2` and up): at `-O1` the constant
  stays materialized and masked where the load was (x86-64 `-O1` +47 in 20
  files).
- Differences (`vcc-same.py` against #1097's head): 179 of 35,550 outputs,
  `-O2` and up only.  Instructions: arm64 `-O2` -107 (13 smaller), x86-64
  `-O2` -494 (16 smaller), none larger.
- Tests: `slot-forwarding/change-zero-fill.vir` (fails on #1097),
  `keep-zero-fill-overwritten.vir` (fails when a store does not clear its
  bytes); `keep-escaped-overlap-join.vir` now uses a memset of 1s.  Suites
  with `-fvir-verify -fvir-check` both targets `-O0` to `-O3`;
  `--equiv slot-forwarding` both targets 0 differ; vir-run-check 0;
  vcc-abi, cxx-run, Stockfish nodes as clang++'s.  Compile time:
  `slot-forwarding` 408 M -> 422 M.
- `slots` is unchanged by it (off: +212 in 37 files): what is left is zero
  fills whose bytes are all overwritten before a read (pr58277-2, pr52979,
  20071202-1: the memset's stores at the lowering), the 32-byte vector
  copies of vector-scalar-operand, and va_list copies.

### P6 Loops: `unroll`, `vectorize`, `carry-placement`

Need the loop forest on VIR (`src/vir/loops.cpp` exists).  `vectorize` is
the largest file (2,676 lines); port it last in the step, behind TSVC
(`src/scripts/vcc-tsvc.py`) loop counts unchanged.

Status (2026-12-07): `carry-placement`, `address-clone`, `vectorize` and `unroll-converted` done; `carry-placement` the first port in the new order
(see "Order and parallel work").
- `carry-placement` on VIR (`vir/pass/carry-placement.cpp`), one row after
  `join-blocks` (the pre-IR order: `join-blocks` ran before it), gated by
  `-fcarry-flags` as before; the pre-IR file is removed.  The same walk: a
  block's instructions but its parameters and terminator as a list
  (`f->scratch`), each carry or borrow compare within 8 behind its addition
  or subtraction unlinked and linked in behind it unless the next
  instruction reads it as a condition; a block whose list changed is
  rebuilt in that order on the editing layer.
- Differences (`vcc-same.py` against dead-params' head: 35,212/35,250, the
  rest the `-E` header paths): `vcc/carry_flags.c` and
  `vcc/bitint_runtime.c` get more carries placed, both better (arm64 1250
  -> 1244 and 8139 -> 8136 instructions, x86-64 1326 -> 1320 and 12727 ->
  12726).  On the pre-IR, instructions that value numbering had forwarded
  (in `sub4`, `a[i]` and `b[i]` loaded again for the compare, and their
  addresses) were still in the block's list and counted toward the window;
  on VIR they are gone, so the borrow is within reach.  SQLite's `.text`
  unchanged on both targets; `-fno-carry-flags` output identical.
- Tests: `src/test/vir/pass/carry-placement/` (carries, a borrow, the
  window's last place, and kept: the next instruction branches on it, past
  the window, a compare that is not a carry).  V0's `carry-placement.c` is
  removed.  `vir-test` 189/189, `vir-shape` 19/19.  Suites with
  `-fvir-passes=verify -fvir-verify`: arm64 2306/2306 and x86-64 2296/2296
  at `-O2` and `-O3`.  `--equiv carry-placement`: 0 differ on both targets.
- Compile time (`vir-passes.py`, suites): 77 M instructions against the
  pre-IR row's 83 M (0.8 % of `@build`).
- `address-clone` on VIR (`vir/pass/address-clone.cpp`), one row after
  `join-blocks` and before `carry-placement` (their pre-IR order), x86-64
  only (`f->target`), gated by `-faddress-clone`; the pre-IR file is
  removed.  Which pointer additions qualify depends only on the use counts
  before the pass, so it is decided first; the blocks with a cloned use or
  an addition left without uses are then rebuilt on the editing layer.
  The VIR target `x8664-linux` stands for Windows x64 too, as before.
- Byte-identical: `vcc-same.py` against carry-placement's head 35,230/35,250,
  the 20 others the `-E` header paths.  SQLite x86-64 `.text` unchanged,
  429 of 1,766 functions changed by both.
- Tests: `src/test/vir/pass/address-clone/` (a load and a store, uses in
  other blocks than the addition, an addition a call keeps; kept: one use,
  a slot's address, an offset past 32 bits, arm64).  V0's
  `address-clone.c` is removed.  `vir-test` 196/196, `vir-shape` 18/18.
  Suites with `-fvir-passes=verify -fvir-verify`: x86-64 2296/2296 at
  `-O2` and `-O3`, arm64 2306/2306 at `-O2`.  `--equiv address-clone` on
  x86-64: 0 differ.
- Compile time (SQLite x86-64, `-fvir-passes=time`): 177 M instructions
  against the pre-IR row's 46 M, 6.7 % of `@build` against 1.8 %.  The
  difference is the editing layer's `finish` (renaming every operand and a
  whole `canon`) on the 429 changed functions; the decision itself costs
  what the pre-IR's did.  A fast path in `finish` for edits that only
  insert and drop instructions in place (no new blocks, no new constants,
  block order kept) would serve `join-blocks`, `carry-placement` and this
  pass; left for a follow-up.
- `vectorize` on VIR (`vir/pass/vectorize.cpp`: the pre-IR's `vectorize.cpp`,
  `byte-reduction.cpp` and `loop-constants.cpp` in one file), one row right
  after `canon` (the pre-IR order: it ran last), at `-O3`, gated as before:
  `-fno-vectorize` turns the loop vectorizer and byte OR off and leaves loop
  constants hoisted, `-fno-hoist-loop-constants` turns the hoisting off and
  leaves the vectorizer on, and `-mgeneral-regs-only` turns both off.  The analysis is the pre-IR's, on VIR's values; the new
  instructions are staged past the function's end with their block and
  committed through the editing layer, new blocks (VPRE, VPH, VB, VX, J and
  the edge blocks rule C4 asks for) placed in front of the loop's header as
  the pre-IR laid them out, so `canon` keeps that order.
- Differences (`vcc-same.py` against address-clone's head: 35,216/35,250,
  20 of the others the `-E` header paths): `pr84478.c` (`-O2`, `-O3`): a
  loop constant (`strpool`'s address) is pinned into an edge block that only
  VIR has, out of the loop: better.  Layout only at `-O3`:
  `loop-ivopts-2.c`, `pr84478.c`, and on x86-64 `builtin-bitops-1.c` and
  `vcc/branch_fallthrough.c`: where the loop's entry is the edge block
  `split` made for a `brif`, the pre-IR took the `brif`'s block as the
  entry and put the vector loop's checks right behind it; on VIR the edge
  block stays and the checks are reached through it.  Redirecting the
  `brif` itself was tried and changed 150 outputs more.
- Tests: `src/test/vir/pass/vectorize/` (an addition loop vectorized, a
  division loop kept); V0's `vectorize.c` is removed (`vir-vectorize.py`'s
  12 C cases still check the reports).  `vir-test` 202/202, `vir-shape`
  17/17, `vir-vectorize` 12/12.  Suites with `-fvir-passes=verify
  -fvir-verify -fvir-check` at `-O0` to `-O3`: arm64 2306/2306, x86-64
  2296/2296.  `--equiv vectorize` at `-O3`: 0 differ on both targets.
  TSVC (macOS only) not run here: there is no macOS host in this setup
  (see Questions for the owner).
- Compile time (`vir-passes.py --sets suites`, `-O3`): 189 M instructions
  against the pre-IR row's 80 M, 1.8 % of `@build` against 0.8 %; the
  editing layer's `finish` on the 647 changed functions.
- `unroll-converted` on VIR (`vir/pass/unroll.cpp`, registry pass `unroll`),
  one row after `canon`, before `simplify-unrolled`; the early pre-IR
  `unroll` row stays on `codegen/vir/unroll.cpp` until its neighbours move.
  The same loops: a header with two predecessors, a chain of blocks back to
  it, a constant trip count, copies at the end of the entry block.  What VIR
  adds: the header's exit may be an edge block in front of the exit (the
  last copy passes its arguments), the entry may be one (a brif's edge with
  arguments, rule C4), and an early exit's values reach its block through an
  edge block per copy.  After a loop with early exits the blocks go in
  reverse postorder, as the pre-IR's `virbuild_block_order_compute`, then
  canon.  One loop at a time, from the end, cfg rebuilt after each.
- Byte-identical: `vcc-same.py` against simplify's head 35,230/35,250, the
  20 others the `-E` header paths.
- Tests: `src/test/vir/pass/unroll/` (a sum unrolled, a search with early
  exits whose entry is an edge block, a loop with a call kept); V0's
  `unroll-converted.c` is removed (it checks after canon, before the row).
  `vir-test` 212/212, `vir-shape` 15/15.  Suites with `-fvir-verify
  -fvir-check` at `-O0` to `-O3` pass; `--equiv unroll` on the suites'
  dumps: 0 differ on both targets.
- Compile time (`vir-passes.py`, suites): 114 M instructions against the
  pre-IR row's 297 M: the size test now comes before the reads after early
  exits (`exit_uses`, 12 % of a TU with many loops); the pre-IR's early
  `unroll` row (823 M) has the same order.

### P7 The rest: `aggregate-copy`, `vector-elements`, `slot-address-loads`,
`address-clone`, `split`, `slot-uses`

Target-shaped rows move into the lowering's prepare step or read target
facts (DESIGN "Target facts").  The pre-IR is then construction only.

Done when (R7's): no optimization runs on the pre-IR, and removing any one
pass changes no test's result except its own.

Status (2026-12-07): `slot-address-loads` done.
- `vir/pass/slot-address-loads.cpp` (registry `slot-address-loads`), a row
  after `canon`, before `promote-again`; `load-of-slot-address.cpp` is
  gone.  The same test as the pre-IR's (a non-volatile load of at most 8
  bytes whose tree of selects, block parameters and i2p/p2i, at most 6
  deep, ends in at most 8 slot addresses inside their slots, nothing
  writing between the parameter's block and the load along single
  predecessors), then the rewrite one level a round on the editing layer:
  a select of loads in place, or a new parameter of the merge block with a
  load at each predecessor's br; the next round takes the loads made.  A
  round rebuilds a block once, so a second load through the same parameter
  waits a round.  Then the selects, i2p, p2i and parameters that only pass
  a pointer and are no longer read go (promotion counts any use of an
  address as an escape).
- Identical: `vcc-same.py` against #1062's head, 35,530/35,550, the rest
  the `-E` header paths.
- Tests: `src/test/vir/pass/slot-address-loads/` (a select, a parameter,
  two levels through i2p(p2i), two loads through one parameter, a loop
  whose latch loads through the header's parameter; kept: a store after
  the merge, a volatile load, a leaf past its slot, a leaf that is no slot
  address, parameters that swap each trip); vir-shape's
  `slot-address-loads.c` fails with the row off.  Suites at `-O1` to
  `-O3` with `-fvir-verify -fvir-check`; `--equiv slot-address-loads` on
  arm64 and x86-64: 0 differ; `cxx-run` 10128.
- Compile time (`vir-passes.py`, suites): 10.6 M instructions against the
  pre-IR row's 17.9 M (a scan for a load through a select or parameter
  first; only then the CFG).

`vector-elements` done.
- `vir/pass/vector-elements.cpp` (registry `vector-elements`), a row after
  `canon`, before `slot-address-loads`; `vector-from-elements.cpp` is gone.
  The same rules, per block: the element stores of one slot followed, a
  vector load of it at offset 0 built from them.  A block where such a
  load has every byte known is rebuilt on the editing layer, the built
  values before their loads.  The x86-64 operator codes (`pblendd`,
  `pbroadcast*`) come from the compiler (`vir::SimplifyHost`); virtest has
  none, so the wide forms that need one are not built there.
- Differences (`vcc-same.py` against #1066's head: 35,512/35,550, 20 the
  `-E` header paths): arm64 `-O2`/`-O3` of neon_zip (714 -> 708 lines of
  assembly), neon_pg (955 -> 953) and vir_asm_vector (482 -> 481): two
  8-byte stores to a slot and a vector load of it (a vector copied through
  general registers) are now a `dup` and an `ins`.  At `canon` they are
  stores to `$0` and `$0+8`; the pre-IR row did not build them.  x86-64
  identical.
- Tests: `src/test/vir/pass/vector-elements/` (two halves, a halfword
  splat, words of bytes, a zero memset's half, a 256-bit constant on
  x86-64; kept: a store through a pointer between, a partial store, a
  volatile load, a load at an offset); vir-shape's `vector-elements.c`
  fails with the row off.  `vir-test` 317/317; suites at `-O1` to `-O3`
  with `-fvir-verify -fvir-check`; `--equiv vector-elements` on arm64 and
  x86-64: 0 differ.
- Compile time (`vir-passes.py`, suites): 127 M instructions against the
  pre-IR row's 49 M, though only blocks with a fully stored vector load
  are rebuilt (probably the finish and `canon` of the 173 functions it
  changes; P10).

`aggregate-copy` done.
- `vir/pass/aggregate-copy.cpp` (registry `aggregate-copy`), a row after
  `canon`, before `vector-elements`; `codegen/vir/aggregate-copy.cpp` is
  gone.  The pre-IR's analysis, run on VIR in place: an instruction that
  becomes one of the same shape is rewritten where it is, the instructions
  made (addresses, constants, field stores) are appended outside every
  block and attached before or after the one that needs them, then the
  blocks with attachments are rebuilt on the editing layer.  The walk
  along a straight line and the scan take the attached field stores as the
  pre-IR's lists had them (cxx/run/ext-vector-bool lost a field at `-O2`
  until they did: a zeroed record copied twice).
- New slot flag `early` (SPEC 6.4b): a retargeted copy's destination, which
  the frame layout gives storage of its own (the pre-IR slot's
  `written_early`, now read from the VIR slot).  New host question
  `vir::SimplifyHost::returns_twice`.  Like `promote-again`, the row drops
  the VIR slots no `slotaddr` names any more after it changed something.
- Differences (`vcc-same.py` against #1067's head: 35,470/35,550, 20 the
  `-E` header paths): 8 files, none larger (lines of `-O2` assembly,
  arm64 / x86-64): 20030408-1 232 -> 93 / 208 -> 94, 20011113-1
  122 -> 116 / 96 -> 92, 20040411-1 23 / 35 -> 27, 20040423-1 24 -> 21 /
  31 -> 22, 20180921-1 862 -> 857 / 956 -> 949, pr92904 x86-64
  6,883 -> 6,871; avx-vir-builtins and vir_empty_record_arg the same
  size.  On VIR the temporaries' copies are seen after `canon` (a
  constant array's initializer copied to a local in 20030408-1).
- Tests: `src/test/vir/pass/aggregate-copy/` (a copy onto itself, a
  temporary retargeted in its block and along a line, a zeroed record's
  copy, a word read from one, a record copied twice; kept: the destination
  escapes, the destination read in between, a volatile store, the
  temporary read after the copy).  The text form keeps no size for an
  `sret` group, so the call-result and result-object cases are covered by
  the C suites and vir-shape's `aggregate-copy.c` only.  `vir-test`
  327/327; suites at `-O0` to `-O3` (`-fvir-verify -fvir-check` from
  `-O1`); `cxx-run` 10128; `--equiv aggregate-copy` on arm64 and x86-64:
  2 differ, both 950628-1, whose retargeted record returns its padding
  byte from another slot's uninitialized memory (as the pre-IR did).
- Compile time (`vir-passes.py`, suites): 234.9 M instructions against the
  pre-IR row's 235.1 M.

### P8 New passes, on VIR only

In order of what V8 and Stockfish measure (`src/scripts/v8/bench.py`,
`src/scripts/stockfish/run.py`): inlining (`PLAN-vir-inline.md`), LICM, SCCP,
exceptions (`PLAN-vir-eh.md`).  Each starts as a VIR pass with tests; none
touches the pre-IR.

Status (2026-12-07), passes with no pre-IR version in this line (`vir-tbaa`'s pre-IR rows, redone
as VIR passes; they run behind `canon`, after `carry-placement`):
- **increment-sink** (`vir/pass/increment-sink.cpp`, `-fsink-increments`, `-O2`): an `add`, `sub` or
  `ptradd` of a constant moves behind its base's last use in the block, and behind the compare of a
  load it would stand between.  `.vir` tests in `src/test/vir/pass/increment-sink`, shape test
  `vir-shape/increment-sink.c` (fails with the row off), `asm-shape/x64-compare-memory-chain.c`,
  runtime test `vcc/increment-sink.c`.  Companion change in the x86-64 lowering: a branch reads the
  flags of its compare across `ptradd`/`add`/`sub` that leave them (`folds.cpp`).  Not ported: the
  pre-IR version's two companions (`rules.cpp` does not fold into an addition of another block that
  stays live; `address-clone.cpp` clones within the block only): without `vir-tbaa`'s allocator
  change for loop headers they do not take the inflate_fast copy loop's latch copies away here.
- **hoist-loop-loads** (`vir/pass/hoist-loop-loads.cpp`, `-fhoist-loop-loads`, `-O2`): a load of a
  natural loop (one preheader ending in a `br`) moves in front of it, with its constant-offset
  address additions, when its block dominates every back edge, exit edge and `ret` of the loop, the
  loop has no call, atomic, barrier, asm, `memcpy` or `memset`, and no store may write its bytes.
  A nest is taken one level a round (up to the pass context's budget, 4).  A store passes when it is
  to the same base value at a disjoint constant offset, or its alias tag (SPEC 7.2: the C type's
  class from the walker under `-fstrict-aliasing`, carried by to-vir; `vir::may_alias`) is another
  nonzero one than the load's; a store through any other pointer of tag 0 stops the loop.  zlib
  (`-fvir-dump-after=hoist-loop-loads` against `-fno-hoist-loop-loads`): `deflate_fast` and
  `deflateSetDictionary` change, `inflate_fast` does not (it stores through `unsigned char *`: tag 0);
  with `-fno-strict-aliasing` nothing in zlib changes.  zbench CPU time, best of 7 interleaved, x86-64:
  total 359.05 ms with `-fno-strict-aliasing` (all tags 0, as before the tag) against 358.66 ms
  (deflate-1 27.60 / 27.88, deflate-6 66.24 / 65.74, inflate unchanged): no measurable change; clang 343.56.
  `.vir` tests in
  `src/test/vir/pass/hoist-loop-loads` (aliasing store, partial overlap, other pointer, tags, call,
  atomic, volatile, variant address, while-loop body, a `ret` path, a nest), shape test
  `vir-shape/hoist-loop-loads.c`, runtime test `vcc/loop-hoist-loads.c` (vir-tbaa's).

### P9 Register allocation at scale

Before the pass count grows: measure `vir/register-allocation.cpp` on V8's
largest functions (budget 200 ns per instruction, target 60, SPEC-vir 22.1)
and decide whether it needs work first.  Can run in parallel with P0-P2.

Status (2026-12-07): measured.  No work needed before more passes; one
superlinear part to fix, as its own change.

Method: `vir::alloc` (sweeps 5 and 6) timed inside v++'s x86-64 lowering by
a temporary patch (not committed), thread CPU time, the best of 7 runs per
function; x86-64 host with 16 threads and a load of 13-16, so single numbers
are rough.  V8 15.9.135 with clang's d8 command lines (`-O3`), the TUs whose
clang objects have the largest functions: 120 tried, 14 compile.  The other
106 stop in the C++ front end with "incomplete class type" errors (first at
`heap-write-barrier-inl.h:339`, `[expr.call]`), the largest Torque CSA files
among them, so those are not measured.  The 12 TUs that compile on main
unpatched, and 2 more with the first two of those checks switched off in the
measuring build: 9 897 functions, 2.97 M VIR instructions.  All 14 pass
`-fvir-verify -fvir-check`.

| instructions | functions | ns/instruction (all) | median | 90 % | worst |
|---|---|---|---|---|---|
| < 100 | 8 648 | 57 | 58 | 87 | 160 |
| 100-300 | 945 | 61 | 53 | 83 | 138 |
| 300-1 000 | 226 | 79 | 78 | 100 | 150 |
| 1 000-3 000 | 49 | 104 | 98 | 152 | 169 |
| 3 000-10 000 | 17 | 98 | 86 | 157 | 163 |
| 10 000-30 000 | 5 | 85 | 78 | 115 | 115 |
| 30 000-100 000 | 4 | 103 | 122 | 132 | 132 |
| >= 100 000 | 3 | 98 | 92 | 115 | 115 |

All together 93 ns (126 ns for each function's first run).  No function is
over the budget of 200 ns; the whole is above the target of 60.  The largest:
`ImplicationProcessor::EnforceImplications` (flags.cc), 1 204 796
instructions, 46 334 blocks, 111 ms (92 ns); `StaticRootsTableGenImpl`'s
constructor, 805 300 instructions, 93 ms (115 ns).  That is 4 % and 3 % of
their TUs' compile time, and cost per instruction does not grow from 10^4 to
10^6 instructions.

The synthetic interpreter loop of `src/scripts/vir-alloc.py` (one loop, a block per
opcode) is over budget and superlinear (`viralloc`, 14,14,5,0 registers):

| instructions | 384 | 1 451 | 5 896 | 23 673 | 94 665 |
|---|---|---|---|---|---|
| ns/instruction | 330 | 487 | 551 | 687 | 1 252 |

At 23 673 instructions `alloc_spill_slots_share` has 42 % of the whole
process's samples (the parser 17 %): it solves liveness again, as one bit per
spilled value per block iterated to a fixed point, so time and memory are
blocks x spilled values, and it gives up above 128 MB.  It also calls
`malloc` per function (SPEC-vir 22.1: none).

Recommendation: go on with the passes.  Separately, replace the dense sets of
`alloc_spill_slots_share` (liveness per spilled value walked back from its
uses, or reuse sweep 5's) and put its arrays in the thread's reservations;
measure on the interpreter loop.  Measure the CSA files once the front end
compiles them again.

### P10 Compile time back

After P7, with the architecture in place: profile the VIR pipeline
(`src/scripts/vir-passes.py`, `perf`), merge passes that walk the function for the
same facts, cache analyses across passes, and remove what the ports made
redundant.  Goal: at or below today's instruction count.

Status (2026-12-08): paused after five fixes (#1088, #1090, #1092, #1093,
#1095: 7715M -> 6680M at -O2, +58 % over before the move); when it
resumes, the next step is the canon-per-edit redesign below.  Baseline, SQLite 3.50.4 amalgamation, `v++
-c` on x86-64 Linux, user-mode instructions (`perf stat`), before the move
(cdcf5bcfe, the parent of PR #1035) against the head of the series (#1086,
84c5f4239):

| level | before the move | #1086 | change |
|---|---|---|---|
| -O1 | 6646M | 7843M | +18 % |
| -O2 | 4228M | 7715M | +83 % |
| -O3 | 4232M | 7729M | +83 % |

Per pass at -O2 (`-fvir-stats -fvir-passes=time`, millions; runs and runs
that changed): `@build` 2217 -> 5672; simplify 287 -> 930 (1654 of 1766
change), promote 178 -> 735, if-conversion 59 -> 401, condition-merge 60 ->
311, slot-forwarding (new) 288, canon 151 -> 250, address-clone 45 -> 234,
promote-again 102 -> 219, increment-sink (new) 170, dead-params 45 -> 155,
redundant-extensions (new) 124, hoist-loop-loads (new) 105, join-blocks 8 ->
66.  The lowering (`@lower`) is unchanged (1186 -> 1220).

Profile of #1086 (`perf record`): `vir::canon` 19.5 %, operand iteration
5.3 %, `Editor::finish` 4.2 %, dominators and successors 6.1 %: every pass
that changes something goes through `finish`, which builds dominators,
renames every operand and runs a whole canon (another dominator build and
two sweeps renumbering everything).  Then the simplifier (3.6 %), slot
escape (1.9 %), `function_compact` (1.7 %).

Fixes, each byte-identical (`vcc-same.py`; only `-E` line markers differ,
the base's own paths):

1. `finish` reuses the dominators it built for canon (`canon_dominated`),
   and canon finds source locations by a forward walk per block instead of
   a binary search per instruction: -O2 7715M -> 7338M (-4.9 %).
2. Dropping unused slots after `promote` and `dead-stores` renumbers
   slotaddr constants one to one; it rehashes the constant table
   (`vir::constants_rehash`) instead of a whole canon: 7338M -> 7101M
   (-3.2 %; +68 % over before the move).
3. `finish` no longer renames every operand before canon: it follows each
   replacement chain to its end in the map, and canon reads operands through
   it as it renumbers them, one sweep instead of two: 7101M -> 6924M
   (-2.5 %; +64 % over before the move).
4. `operand_iterator_init` is inline for the opcodes whose operands are only
   fields (no list of extra words); the others go out of line as before:
   6924M -> 6707M (-3.1 %; +59 % over before the move).
5. canon renumbers an instruction in its new slot instead of through two
   copies on the stack: 6707M -> 6680M (-0.4 %; +58 % over before the
   move).  Building the predecessor lists at the end of canon, so that the
   next pass's `cfg_build` is free, was tried and lost (+0.1 %).

Where it stands (6680M against 4228M): `@build` 5672M -> 4654M.  What is
left is mostly structural: every pass that edits pays a whole canon
(dominators, two sweeps over every operand); canon is still 19 % of the
compile, half of it the sweep that finds constants in order of first use.
Next: fewer canons (passes whose edits keep the order, and rounds that canon
once at the end), and the passes' own costs (if-conversion 59M -> 295M,
condition-merge 60M -> 245M, promote 178M -> 433M, simplify 287M -> 785M).

Where the remaining +2452M goes (SQLite -O2, 6680M against 4228M; `perf
record` of both builds, self instructions grouped by mechanism, millions):

| mechanism | before | now | change |
|---|---|---|---|
| canon (`canon_dominated`) | 115 | 1095 | +980 |
| editing layer (`Editor::finish`, `copy`, `function_compact`, list operands) | 0 | 304 | +304 |
| CFG and dominators rebuilt after each edit (`successors_build`, `dominators_build`, `cfg_build`) | 68 | 355 | +286 |
| the simplifier's own work | 234 | 505 | +271 |
| other passes' own work (slot-forwarding 124, promote 115, join-blocks 49, address-clone 47, increment-sink 33, dead-params 30, redundant-extensions 27, ...) | - | - | about +600 |
| alias and escape (`slots_escaping` per pass, `slot_colour`) | 89 | 230 | +142 |
| constant table, known bits, operand iteration | 120 | 270 | +150 |
| front end, lowering, assembler (noise and the builder's new constants) | 1149 | 1347 | +198 |
| the builder's walk and pre-IR passes (gone or moved) | 1654 | 983 | -670 |

Per pass (`-fvir-passes=time`, before -> now, millions): simplify (all four
rows) 501 -> 1119, slot-forwarding 0 -> 267, promote 178 -> 433,
if-conversion 59 -> 295, condition-merge 60 -> 245, address-clone 45 ->
180, increment-sink 0 -> 125, redundant-extensions 0 -> 122, to-vir 93 ->
175, hoist-loop-loads 0 -> 81, dead-params 45 -> 117, canon 151 -> 210,
join-blocks 8 -> 61; the walk itself 608 -> 626.

So it is one structural cost more than many small ones: canon, the editing
layer and the CFG/dominator rebuild that each edit triggers are 1570M,
two thirds of the gap, paid once per pass that changes anything (most
passes change most functions: simplify 1654 of 1766, promote 1597,
slot-forwarding 1458, join-blocks 1352).  The passes' own work is the
remaining third, partly offset by the walk's 670M less.  The largest next
step is therefore canon per edit: an edit that keeps the block order and
appends nothing (most of slot-forwarding's, join-blocks', dead-params') can
renumber without dominators and without the constant sweep.

Next step when P10 resumes: that canon-per-edit redesign.  Output must stay
byte-identical, and canon numbers constants in order of first use, so a
cheaper renumbering must give the same order (or the change is argued and
the suites rerun at every level).  (`shift-counts` reported a change on
every run; it now says when it narrowed, 33 of 1766, so its row above is
fixed in the counts, not in time.)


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
| P10 | the profile and `src/scripts/vbench.py` instruction counts before and after, against P0's baseline (the goal is reported, not a gate) |

### Checks waiting for macOS

What the validation table asks for and only a macOS host runs (Homebrew Tcl,
meson, Apple's toolchain); run them in one go on the step's branch, top PR of
the stack, and record the result in the step's status:

| Check | Command | For |
|---|---|---|
| TSVC checksums unchanged, loops vectorized = the pre-port count | `src/scripts/vcc-tsvc.py --why` on the candidate and on the pre-port base | P6 `vectorize`; P5's promotion on VIR (the loops reach the vectorizer through it) |
| SQLite TCL tests, speedtest1 hash | `src/scripts/sqlite/run.py all` | P5 `dead-stores` (#1082), `slot-forwarding` (#1083), promotion on VIR, and each later P5 PR |
| PostgreSQL `meson test` | `src/scripts/pg/build.sh clang && src/scripts/pg/build.sh vcc` | P5 `dead-stores` (#1082) and each later P5 PR |
| zlib bytes and speed | `src/scripts/zlib/run.py all` | P5's later PRs (forwarding) |

## Order and parallel work

V0, P0 and P1 first, in parallel (different files).  P2 proves the
path.  Then the ports go from the end of the pre-IR pipeline backwards
(decided 2026-12-07, after P3's `join-blocks` and `dead-params`): a VIR pass
runs after `canon`, so porting a pass from the middle moves it behind every
pre-IR row that followed it (`condition-merge` feeds `if-conversion`, which
feeds `unroll-converted` and `vectorize`).  Ported last to first, each new
row lands right after `canon` with everything that followed it already on
VIR, and the order never changes: `carry-placement`, `address-clone`,
`vectorize`, `unroll-converted`, `if-conversion`, `condition-merge`, then
P4's `simplify` and the rest of P5 and P7.  Each pass its own PR; P9 any
time.  Do the
robustness steps R1, R2 and R6 before P5: the memory pass is where a wrong
alias rule miscompiles silently.

## Questions for the owner

1. Is "identical first, improve after" right for every port, or may P4/P5
   change output in the same PR when the suites show it is better?
2. Should the walker's known values (P5's last piece) go at all at `-O1`, or
   stay as the cheap path?
3. The simplifier folds `i2p(p2i(p))` to `p`, as the pre-IR did (vir-shape's
   `simplify.c`: an inlined compound literal's address), which SPEC-vir 6.7
   says no rule does: the `p2i` may be the only exposure of a slot, and
   dead removal can then drop it while the slot stays declared exposed.
   Narrow the fold (no slot-based `p`), or change 6.7 to allow it?
   (CodeRabbit on #1050.)
4. P6's TSVC row (loops vectorized, checksums unchanged) needs a macOS
   host, which the sessions here do not have: run `src/scripts/vcc-tsvc.py`
   against the pre-port base and record it, or waive it for P6?

- The `unroll` row on VIR (2026-12-07): the row runs `vir/pass/unroll.cpp` after `canon`,
  before `simplify`; `codegen/vir/unroll.cpp` and `constants.cpp` are gone (the one helper
  slot promotion still uses, `virbuild_value_integer_constant`, is static there).
  `vir-shape` `unroll.c` checks at its own stage.  Differences (`vcc-same.py` against the
  simplify row's head): 35,521/35,550, the `-E` modes and one file,
  `vcc/vector-scalar-operand.c` (all 9 code modes): the VIR pass unrolls the comparison loops
  there that the pre-IR one did not, 67,772 to 67,484 lines of x86-64 `-S`.  Suites: vcc
  2371/2371, `vir-shape` 18/18.

- `slot-uses` (2026-12-07): not a row any more.  Which slots a load reads was then part of
  `to-vir` (`codegen/vir/pipeline.cpp`), the one reader: it left out a store to a slot no
  load reads, as before.  Since P5 that is `dead-stores`, after `canon`: it removes the
  non-volatile stores to an unread, unpinned slot whose address does not escape.  Identical: `vcc-same.py` against the unroll row's head, all but the
  `-E` modes.

- `split` (2026-12-07): not a row any more.  `to-vir` splits the critical edges into blocks
  with parameters before it converts (VIR's rule, not a target's: a construction step), so
  the pre-IR rows are construction only.  Identical: `vcc-same.py` against the unroll row's
  head, all but the `-E` modes.

- Validation of the stack #1074-#1077 (2026-12-07, at #1077's head): the C suites with
  `-fvir-verify -fvir-check`, arm64 `-O0` to `-O3` 2371/2371, x86-64 `-O2` and `-O3`
  2361/2361; `cxx-run` 10128; `vir-test` 337/337; `vir-shape` 18/18.  `vir-dump.py --equiv`
  per pass on the suites' units after `canon`, both targets: `simplify`, `unroll`,
  `vector-elements`, `slot-address-loads` 0 differ; `aggregate-copy` 2 differ, both
  gcc/950628-1 (`f`, `g`): a 6-byte record copied through three temporaries into an 8-byte
  slot and returned as one load, whose padding byte and two tail bytes nothing writes.
  After the pass the stores go to the last slot directly, and the interpreter fills each
  slot's unwritten bytes differently, so those indeterminate bytes differ (the run reports
  "unwritten"); the written bytes are the same.  Not a miscompile.
- The pre-IR now runs construction only: the rows that are not on VIR are `thread`, `rpo`,
  `preds`, `seal`, `promote`, `trivial` and `to-vir` (which splits the critical edges and
  finds the slots loads read as it converts); every optimization row is a VIR pass.
- The simplifier's constant folds on the shared table (2026-12-07): `simplify/rules.cpp`
  folds integer add, sub, and, or, xor, mul and shl through `common::integer_operate`, icmp
  through `common::integer_compare`, fadd/fsub/fmul/fdiv through `common::float_operate` and
  ftrunc's rounding through `common::float_round` (`common/constant-arithmetic.h`, the
  front ends' table), no host arithmetic of their own.  VIR's shl reads its count modulo the
  width; the shared operation traps outside it, so the count is masked first
  (`pass/simplify/change-constants-shared.vir` fails without the mask).  The conversions
  (s2f, u2f, fext) stay host conversions: the table has none.  Identical: `vcc-same.py`
  against #1077's head, all but the `-E` modes.

- The x86 operator rules out of the shared simplifier (2026-12-07).  The rule: a pass about one
  target's opcodes lives in `arch/<cpu>/vir/` and registers as a row of that target alone
  (`VirbuildPassFlagTargetX64`, which also leaves the conditional rows' "previous row" alone);
  the shared passes in `vir/` never see a target's opcodes.  `arch/x64/vir/operators.cpp`
  (row `x86-operators`, after `join-blocks`) holds pmaxsw/pminsw from the elementwise max,
  the reassociated sum and difference with z's load (and its single-use ptradd) behind the
  sum, pand with all ones, and the shift by a constant vector count; what they leave unused
  goes through the new shared `vir::dead_values_remove` (`vir/dead-values.cpp`).
  `vir::SimplifyHost` loses `x86_operator_is` and `x86_shift_immediate_code`; it keeps
  `x86_operator_code` for vector-elements, whose x86 vector building moves next.  The row is
  after `join-blocks` because the first simplify row sees the sum and the difference in
  blocks of their own (the old rules fired in a later simplify row, or not at all).
  Differences (`vcc-same.py` against #1079's head): 35,524/35,550, the `-E` modes and two
  files at x86-64 `-O2`, `-O3` and `-S`: `vcc/sse-add-sub-reassociate.c` (`widths`, three
  sums reassociated the old placement missed: 9 instructions fewer, no register copies) and
  `vcc/avx-load-fold.c` (two 256/512-bit sums reassociated, the same count).  Stockfish 17.1
  AVX2 `-O2`: the same bench nodes, 0.833 of clang++'s nodes/s against 0.840 (noise).  Tests:
  `vir-shape` `x86-operators.c` (pmaxsw, the reassociation with the load moved).  Suites:
  x86-64 `-O2`/`-O3` with `-fvir-verify -fvir-check` 2361/2361, arm64 2371/2371.

- vector-elements' x86 vectors out of the shared pass (2026-12-07), by the same rule: the scan
  (the element stores of one slot in a block, each vector load of it rebuilt before the load)
  is `include/vir/vector-elements.h`'s `blocks_build`, which takes what to build for which load
  sizes.  The shared pass builds 128-bit vectors; `arch/x64/vir/vector-elements.cpp` (row
  `x86-vector-elements`, x86-64 alone, right after it) builds the 256- and 512-bit ones (I64x4
  and I64x8 are AVX2's and AVX-512's: vsplat, `vpbroadcast[bwd]`, `vpblendd`).
  `vir::SimplifyHost` has no x86 field left.  Identical: `vcc-same.py` against #1080's head,
  all but the `-E` modes; `--equiv vector-elements` 0 differ (the shared registry pass
  alone: virtest does not run the `x86-vector-elements` row, so this says nothing of the
  256- and 512-bit rewrite).  The wide rewrite's checks are the compiler's: `vir-shape`
  `x86-vector-elements.c` (a broadcast and a vsplat, the slot gone); the two wide virtest
  units became `keep-wide-*.vir` (the shared pass leaves a 256-bit vector).
