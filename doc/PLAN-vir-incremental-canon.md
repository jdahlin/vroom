# Incremental canon on VIR

Status: step IC1 is done (2026-12-27); IC0 and IC2-IC4 are a proposal
(2026-12-18).

`vir::Editor::finish` ends every structural edit with `canon_dominated`, which
copies the whole function again.  On V8's `maglev-graph-builder.o` that sweep
is 10% of the compile (8% in the function itself, the rest in the iterators it
calls); `finish` itself is 9%.  This document says what would let a sweep
touch less than the whole function, and what it costs.

## Measured (2026-12-18, `-O2`, CPU 1, `perf` and counters, nothing committed)

| | `maglev-graph-builder.o` | `turbolev-frontend-pipeline.o` |
|---|---|---|
| `Editor::finish` calls | 22,347 | 27,586 |
| of those, nothing changed | 13 | 17 |
| instructions canonicalized, total | 55.9 M | 48.4 M (3,100 a call at the mean) |
| instructions at or after the first dirty block | 21.8 M (39%) | 19.0 M (39%) |
| calls whose first dirty block is in the last tenth | 10,520 | 14,497 |
| calls that insert a constant | 6,256 (28%) | 6,023 (22%) |
| calls that add a block | 0 | 0 |
| `dominators_build` inclusive | 4.0% | 4.0% |
| `canon_dominated` inclusive | 9.8% | 10.1% |

"First dirty block" is the lowest block that the edit restarted (rebuilt at the
end of the array) or that holds the lowest value the edit replaced.  Everything
before it is, byte for byte, what canon would write again.

Reading the table: about 60% of what canon copies is unchanged prefix.  Half of
the calls are near the end of the function (small suffix); the mean is pulled
up by early edits in large functions.  A perfect suffix-only canon would save
at most 60% of the sweep, about 6% of a TU, minus what the bookkeeping costs.
That bounds the whole proposal; the rest of this document is about whether the
bound is reachable and what else the same change buys.

## What canon guarantees (SPEC-vir.md 2.3, 2.4) and what each guarantee costs an edit

| Invariant | Broken by an edit that |
|---|---|
| Value operands have a smaller index than their user | rebuilds a block at the end of the array: its values now have the highest indices, and uses in later blocks point forward |
| Blocks are in dominance order, contiguous, none unreachable | changes an edge, adds or drops a block |
| No `nop` in the block region | replaces a value (its instruction becomes a `nop`) |
| Constants first, unique, in order of first use, none unused | inserts a constant, or replaces the last use of one |
| Locations and debug values are sorted by instruction index | moves any instruction |

Today one sweep restores all five by writing a second copy of the function.
Dominators are rebuilt first (`finish` calls `analyses_invalidate` and
`dominators_build` every time), because the block order and each block's
immediate dominator are inputs to the sweep.

## Design

Three changes, in the order they pay.  Each keeps "canonical out" as the
contract between passes; the change is how `finish` gets there.

### IC1: skip the dominators when no edge changed (done)

`Editor` compares the terminator each rebuilt block gets with the one it had
(`edges_changed`, set by `block_add` too).  When none differs and the dominators
were valid, `finish` does not call `dominators_build`.  A new constant no longer
invalidates the analyses.

An edge changed in place, not through the editor, is the pass's to report
(`vir::analyses_invalidate`, what `vir.h` always asked for); `finish` used to
hide a pass that did not.  Two did not: the simplifier's exchange of a branch's
targets and `thread-branches`' decided branch.  With `-fvir-passes=verify` or
`=analyses`, and in `virtest`, every `finish` that keeps the dominators compares
them with fresh ones, and `pass_run` does after every pass.  No separate
`-fvir-canon-check` was needed.

User-mode instructions (callgrind), `-O2`, x86-64, one thread:

| | before | after | |
|---|---|---|---|
| SQLite's amalgamation (3.54.1) | 21,073 M | 20,674 M | -1.9% |
| `src/vir/pass/vectorize.cpp` (C++) | 6,145 M | 6,067 M | -1.3% |

`finish`'s calls of `dominators_build` were 3.9% and 3.8%, which bounded it.

**Left: the predecessor lists.**  Canon drops them although they still hold when
every block keeps its number, and the next `cfg_build` makes them again.  Keeping
them was tried and took the totals to 20,396 M (-3.2%) and 5,991 M (-2.5%).  It
changed 51 of 4,541 programs at `-O1` on arm64, all through `cold-blocks`, which
reads the lists without calling `cfg_build` and so depends on what the pass before
it left (TODO.md).  Do it once that pass asks for them.

### IC2: canon only from the first dirty block

`finish` computes `first_dirty`, the lowest block that was restarted or that
contains a replaced value (found by one pass over the map, with a binary search
over the block array).  Blocks before it keep their instructions, their indices
and their operands.  The sweep then runs over blocks `first_dirty ..` only:

1. The prefix is not read: its end index `p` is `blocks[first_dirty].first`
   (or `old_insn_count` if the dirty block was appended).
2. The suffix is copied to the other array starting at `p`, renumbering as
   today but with `tmp[]` holding prefix values as themselves
   (`tmp[v] = v` for `v < p`, or tested by `v < p`, one compare).
3. The prefix is memcpy'd in (about 2 to 3 cycles an instruction against about
   100 for a canon sweep), or, if the two arrays are swapped lazily, not
   copied at all.
4. Locations and debug values are sorted by instruction index: binary-search
   the first entry at or after `p`, keep everything before it, rewrite the
   rest.
5. `constant_table_rebuild` is skipped unless constants changed (IC3).

The replaced values in the prefix are the subtle part: a value `v` before the
dirty block can only be replaced by a value that dominates its uses, so the
users of `v` are at or after `v`, in blocks the dirty start already covers when
`first_dirty` is the block of the lowest replaced value.  That is why the
replaced values count in the definition of `first_dirty`.  Operands in the
prefix cannot mention a replaced value of a later block, so the prefix needs no
renaming.

Expected: the 39% of the table, so about 61% of the sweep gone, 5 to 6% of a
TU, less the cost of computing `first_dirty` (one pass over the map: 4 bytes a
value, cache friendly; it can be fused with `Editor`'s existing map reset).

### IC3: constants outside the shift

A constant inserted in a block must live in the constant region at the front
(2.3), so adding one moves every block instruction, and the suffix argument
fails for the 28% of calls that insert one.  Two ways out:

- **Relaxed constant region (recommended).** Split the invariant: "valid form"
  (regions, dominance order, no unreachable block, no `nop`) is what a pass
  needs; "canonical form" (constants unique, ordered by first use, none unused)
  is what the printer, the tests and the register allocator expect.  `finish`
  produces valid form; unique constants are kept by `constant_find` at insert
  time (the hash table already exists), and an unused or reordered constant is
  tolerated until `canon` runs once before lowering and in `virtest`.  A new
  constant is appended at the end of the constant region by moving the first
  block instruction... which shifts again.  So the constant region needs
  headroom: reserve a few dozen slots between the constants and the first
  block instruction at the builder's canon (as `nop` placeholders counted as
  part of the constant region, skipped by every sweep), and a full canon when
  they run out.  This is the one piece that changes SPEC-vir.md (2.3, 2.4,
  verifier rule S1) and every consumer of `constant_count`.
- **Fall back to full canon when a constant is added.**  No spec change; the
  28% of calls keep the full price, so the saving drops from about 61% of the
  sweep to about 40%.

Start with the fallback (IC2 alone) and measure; do the relaxed region only if
the 28% turns out to carry most of the remaining cost.

### IC4: batching (what the relaxed form also allows)

Once valid form is separate from canonical form, consecutive passes on one
function can skip the final renumbering between them: a pass that needs only
valid form runs on the previous pass's output.  This is the larger lever (the
canon count falls with the pass count, not with the suffix), and needs each
pass's row to say which of the two forms it requires (as `needs` and `keeps`
say it for analyses today).  Out of scope here; the relaxed form of IC3 is its
precondition, which is the reason to prefer IC3's first option.

## How it is proved correct

Canon is deterministic, so the incremental result can be compared with the full
one byte for byte:

- A `-fvir-canon-check` developer option (a row in `CC_OPTIMIZATIONS`'s
  developer options, no environment variable) runs the full sweep on a copy of
  the function after every incremental `finish` and fails on the first
  difference in instructions, blocks, extra lists, locations, debug values or
  the constant table.  CI's `checks` job runs the C and C++ suites with it.
- `vtest vir-equiv` (the interpreter before and after each pass) and
  `vir-shape` run unchanged.
- A selftest in `src/bin/virtest/edit-test.cpp`: random edits (replace, restart, insert,
  with and without constants and debug values) on random canonical functions,
  both ways, compared.  It must fail with IC2's `first_dirty` forced one block
  too late, which is the bug it exists to catch.

## Steps

| Step | Does | Gate |
|---|---|---|
| IC0 | Counters in `Editor::finish` kept behind the check option: calls, suffix size, constants inserted, edge changes; the table above becomes a command, not a one-off | numbers reproduce this table |
| IC1 | **Done**: skip `dominators_build` when no edge changed; the predecessor lists are left | `-fvir-passes=verify` clean on vcc, gcc, cxx-run; output byte-identical |
| IC2 | Suffix sweep from `first_dirty`, full sweep when constants are added | the same check; target 4% or more of cycles on `maglev-graph-builder.o`, else stop here |
| IC3 | Relaxed constant region, if IC2's remaining cost is the constant-inserting calls | SPEC-vir.md 2.3 and 2.4, verifier S1 updated; every `constant_count` user audited |
| IC4 | Batching, as its own plan | not started |

## Rejected

- **Stable value ids and per-block linked instruction lists** (no index order
  at all): removes the invariant instead of restoring it, so canon disappears.
  It rewrites the IR core, the interpreter, both lowerings, the allocator and
  every pass that scans forward and relies on definitions before uses.  Not for
  a 10% cost.
- **Block slack** (each block with spare capacity, rebuilt in place): keeps
  other blocks' indices when a block grows, but needs `nop` gaps in the block
  region, which every forward sweep and the lowerings would have to skip, and
  fragmentation to compact.  IC2 gets the same effect for the part of the
  function after the edit without that.
- **Typed editors** (an `Editor` kind that proves a pass only renames, so it
  uses `rename` plus `compact`): every pass in `src/vir` rebuilds blocks with
  `block_restart`, `copy` or `insert`; only 3% of `finish` calls end with the
  instruction count unchanged.  Worth about 0.3% of a TU.

## Open questions

- Is the suffix really contiguous in the order that `finish` builds blocks?
  The probe assumed block `b` precedes block `b+1` in index order, which holds
  after canon; a pass that restarts blocks in a different order than the array
  order must not make `first_dirty` wrong.  IC0 checks it.
- Debug values: `debug_values_move` anchors a value to the old range of a
  restarted block, which may be before the dirty start (a value in an early
  block that follows an edited one); IC2 must treat such a value's block as
  dirty.
- Inlining (`vir/inline.cpp`) edits the caller by adding blocks; none of the
  22 k calls measured added one, since inlining runs in its own path, so it
  keeps the full sweep.
