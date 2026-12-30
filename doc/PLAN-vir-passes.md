# VIR's optimizer: rules for a pass, and compile time

Open steps with an issue: [#2196](https://github.com/jdahlin/vroom/issues/2196).

Status (2026-12-24): steps V0 and P0-P9 are done: every optimization is a pass
on VIR, one file each (`src/vir/pass/`, target-specific ones in
`src/arch/*/vir/`), in the order of `codegen/vir/pass-table.cpp`
(OPTIMIZATION.md lists them).  P10, winning back compile time, is paused.

| Step | What it gave |
|---|---|
| V0 | a shape test per pass (`vtest vir-shape`): C in, VIR after the pass checked, the check fails with the row left out |
| P0 | the bridge: VIR passes run in the compiler; dumps that `virtest` reads (`-fvir-dump-after`, `vtest vir-roundtrip`) |
| P1 | the interpreter (`vir/interpret.cpp`, SPEC-vir.md 13), checked against compiled code (`vtest vir-run-check`) |
| P2 | `redundant-extensions`, the first port, on known bits (`vir/known-bits.cpp`) |
| P3 | the editing layer (`include/vir/edit.h`) and the control flow passes |
| P4 | the simplifier and value numbering |
| P5 | one memory pass in place of several: alias rules in `vir/alias.cpp`, `slot-promotion`, `slot-forwarding`, `dead-stores` |
| P6 | `unroll`, `vectorize`, `carry-placement` |
| P7 | `aggregate-copy`, `vector-elements`, `slot-address-loads`, `address-clone` |
| P8 | passes that exist on VIR only, such as `hoist-loop-loads` and `increment-sink` |
| P9 | register allocation at scale: measured, no work left |

## Rules for a pass

- **Tests in VIR's text form**: `src/test/vir/pass/NAME/*.vir`
  (`; PASSES: canon,NAME`, `vtest vir`), and a shape test from C.  Each fails
  with the pass removed.
- **Checked against the interpreter**: `vtest vir-equiv` runs functions of the
  suites before and after every row that changed them.  A row no function shows
  to be right fails that suite.
- **The verifier runs after every pass in CI** (`-fvir-passes=verify`).
  Verification must not change which rows run.
- **A pass reports a change only when it made one**: rows marked "if changed"
  depend on it, and so does compile time.
- **Off switches**: a pass clang always runs has none; one of our own gets a row
  in `src/vroom/codegen-options.cpp`.
- **Target opcodes**: a pass about one target's opcodes lives in
  `arch/<cpu>/vir/` and is a row of that target alone
  (`VirbuildPassFlagTargetX64`).  The shared passes never interpret a target's
  opcodes.
- **Order matters.**  A new row says why it stands where it does.

## P10: compile time (paused 2026-12-08)

Moving the optimizer to VIR cost instructions.  SQLite 3.50.4's amalgamation,
`-c` on x86-64 Linux, user-mode instructions: `-O2` 4228 M before the move,
7715 M after it, 6680 M after five fixes (#1088, #1090, #1092, #1093, #1095).
These numbers are from 2026-12-08; the pass list has grown since and nobody has
measured again.

Two thirds of the difference is one structural cost: every pass that changes
something goes through `Editor::finish`, which rebuilds the control flow graph
and the dominators and runs a whole canonicalization.  The proposal is
[PLAN-vir-incremental-canon.md](PLAN-vir-incremental-canon.md).  Output must
stay byte-identical: canon numbers constants in order of first use, so a
cheaper renumbering has to give the same order.

Its step IC1 (2026-12-27) keeps the dominators when an edit changes no edge:
1.9% fewer instructions on SQLite, 1.3% on a C++ file.

**Skipping rows that cannot apply was measured and not built** (2026-12-27).
A prototype skipped a row when a fact of the function, computed again after each
change, decides it: the 18 loop passes without a back edge, `float-pairs` and
`vector-scalars` without a float or vector value, `merge-slot-stores` without a
slot.  The output was the same; user-mode instructions at `-O2`, on top of an IC1 that
kept the predecessor lists too: SQLite 20,396 M to 20,203 M (-0.95%), `src/vir/pass/vectorize.cpp` 5,991 M to
5,989 M (-0.03%).  Most rows already return early, and the control flow graph
that a skipped row does not build the next one does.  What rows that change
nothing cost is in functions that have loops, slots and floats, where no such
fact decides.

The 2026-12-24 review found the same cost as a real slowdown:
`delete-loops` canonicalizes after each loop it deletes, so 1000 empty loops
took 0.6 s and 2000 took 3.4 s.  Fixed since.

## Open questions

1. The simplifier folds `i2p(p2i(p))` to `p`, which SPEC-vir.md 6.7 said no
   rule does: the `p2i` may be the only exposure of a slot.  Answered
   (2026-12-25): 6.7 allows the fold, as LLVM does it, and a `p2i` that nothing
   uses exposes nothing.
