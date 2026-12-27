# VIR (src/vir, src/include/vir, src/codegen/vir) — review notes

Commit 1a884b98a4, read only.  Paths are relative to `src/` unless they start with `doc/`.

## Coverage

Line counts (`wc -l`): `src/vir/*.cpp|h` 19,8xx + `vir/pass/` 28,759 + `vir/pass/simplify/` 3,849
(52k); `include/vir/` 3,3xx; `codegen/vir/` 16.0k.

Read in full:
`include/vir/vir.h` (1264), `vir/vir.cpp` (1374), `vir/vir-internal.h` (102), `vir/edit.cpp` (331),
`include/vir/pass.h` (281), `vir/pass-list.cpp` (537), `codegen/vir/pass-table.cpp` (1404),
`codegen/vir/pass-table.h` (82), `codegen/vir/pipeline.cpp` (196), `vir/inline.cpp` (838),
`include/vir/inline.h` (48), `vir/pass/natural-loop.h` (126), `vir/pass/loop-motion.h` (114),
`vir/dead-values.cpp` (80), `vir/alias.cpp` (231).

Read in large part (data structures, main loop, the functions cited):
`vir/register-allocation.cpp` (3928: lines 1-330, the reservations, `alloc_block_enter`,
`alloc_spill_slots_share`, `alloc_stores_hoist`, the function list), `codegen/vir/build-attempt.cpp`
(755: 150-570), `vir/facts.cpp` (333), `vir/pass/hoist-loop-values.cpp` (341), `vir/pass/load-sink.cpp`
(342), `vir/pass/address-sink.cpp` (311), `vir/pass/simplify.cpp` (1145: arrays, state, driver),
`vir/interpret.cpp` (2526: frames and calls), `codegen/vir/builder.h` (518: first 140),
`codegen/vir/lower-memory.cpp` (1192: slots), `vir/pass/delete-loops.cpp` (550: 200-300),
`vir/pass/unroll.cpp` (1238), `vir/pass/unroll-branches.cpp` (1071), `vir/pass/vectorize.cpp` (4522)
(the last three: structs, helpers and copy routines only).

Sampled by `rg` only (definitions, state, calls of the analyses): every other file of `vir/pass/`,
`vir/known-bits.cpp`, `vir/slot-colouring.cpp`, `vir/loops.cpp`, `vir/compact.cpp`,
`vir/debug-locations.cpp`, `codegen/known-bits.cpp`, `codegen/vir/simplify.cpp`,
`codegen/vir/builder.cpp`, `include/vir/register-allocation.h`, `include/vir/interpret.h`.

Not read: `vir/parse.cpp` (3021), `vir/print.cpp` (1342), `vir/verify.cpp` (1836),
`vir/register-allocation-check.cpp` (819), `-print.cpp` (357), `vir/synthetic-target.cpp`,
`vir/layout.cpp`, `vir/byte-shuffle.cpp`, `codegen/vir/lower-value.cpp` (3712), `lower-call.cpp` (2166),
`lower-asm.cpp` (1561), `lower-soft-float.cpp` (1062), `lower-control.cpp`, `lowering-driver.cpp`,
`exceptions.cpp`, `variables.cpp`, `debug-values.cpp`, `bin/virtest`, `bin/viralloc`, most pass
bodies (rule tables of the simplifier, the vectorizer's analysis).  Docs: `PLAN-vir-passes.md` and the
head of `PLAN-vir-incremental-canon.md` read; `SPEC-vir.md`, `OPTIMIZATION.md`, `PLAN-vir-inline.md`,
`CODEGEN-miscompiles.md`, `TODO.md`, `STATUS.md` grepped for each finding's identifiers.

## State of the module

The format is small and sound: a 16-byte instruction, a 36-byte block, arrays in per-thread
reservations that never move, hash-consed constants stamped with a generation, one editing layer
(`vir::Editor`) that every pass ends through.  The pre-IR is gone (doc/STATUS.md:49; no `preir.h`,
`ssa-construction.cpp` or `to-vir.cpp` in `codegen/vir/`), and there is one simplifier and one
lattice known-bits.  What has grown around that core is the cost: the `-O2` pipeline is a hand-ordered
table of 105 rows of which 43 rerun one of 62 passes (simplify eleven times), the order is steered by
five interacting row flags, every pass keeps its own thread-local arrays reserved at the function
limit, and the helpers a pass needs (an integer constant's value, a loop and its counter, a block's
predecessor, a copy of a block through a value map, use counts) are written again in pass after pass.
Compile time of the pass pipeline is a known, measured problem (PLAN-vir-passes.md P10,
PLAN-vir-incremental-canon.md); the notes below add what those documents do not name.

## DUPLICATION

### [medium] [CONFIRMED] Nine readers of an integer constant, which disagree on i32
`vir/alias.cpp:31` (`alias::integer_constant`, the shared one: `b | c << 32`, no sign extension),
`vir/pass/if-conversion.cpp:49`, `vir/pass/unroll.cpp:410`, `vir/pass/condition-merge.cpp:74`,
`vir/pass/vectorize.cpp:300` (these four sign-extend an i32), `vir/pass/aggregate-copy.cpp:109`
(member), `vir/pass/pointer-inductions.cpp:50` (`ptr_constant`, unsigned), `vir/pass/loop-rounds.h:20`
(`round_constant`), the simplifier's `value_integer_constant`.  SPEC-vir.md:233 says an i32 `iconst`
has `c` = 0, so the shared function returns 4294967295 for `i32 -1` and the private ones -1: see
BUGS.  Fix: one `vir::iconst_value(f, v, &k)` in `vir.h` that sign-extends by type, plus an
`_unsigned` form; delete the copies.

### [medium] [CONFIRMED] A loop is found by at least eight private routines
`vir/loops.cpp` (`loops_build`, used by the lowerings and the allocator), `vir/pass/natural-loop.h:13`
(`LoopFinder`, four users), `vir/pass/unroll.cpp:58` (`Loop`), `vir/pass/unroll-branches.cpp:66,164`
(`BranchLoop`, `loop_blocks`), `vir/pass/delete-loops.cpp:41`, `vir/pass/pointer-inductions.cpp:37`,
`vir/pass/loop-rounds.h:77` (`LoopRounds`), the simplifier's own loop arrays
(`vir/pass/simplify.cpp:47`: `loop_innermost/start/end/parent`), `vir/pass/block-order.cpp:75`
(`LoopGroups`), the vectorizer's.  With them, the counter of a loop (start, step, a narrow counter
extended each round, trip count) is recognized separately in `unroll.cpp:70-73`,
`unroll-branches.cpp:73-76`, `loop-rounds.h`, `delete-loops.cpp:52-54`, `step-compare.cpp`,
`induction-offsets.cpp`: the fields `first, step, narrow, narrow_signed, trips` appear in three
structs.  Harm: each has its own notion of preheader, latch and "ends", so a fix in one (the i32
step below; R24-10's cost) does not reach the others.  Fix: `LoopFinder` + one `LoopCounter`
record in `vir/pass/` that unroll, unroll-branches, loop-rounds and delete-loops fill through one
function.

### [medium] [CONFIRMED] Copying blocks through a value map: five implementations
`vir/pass/unroll.cpp:897` (`unroll_copy`), `vir/pass/unroll-branches.cpp:435` (`copy_insn`, with its
own copy of call/ret/br lists into `extra`), `vir/pass/loop-rounds.h:298` (`instructions_add`,
`round_add`), `vir/pass/vectorize.cpp:1627` (`insn_clone`), `vir/inline.cpp:282` (`Splicer::splice`,
the only one that handles switch, asm, landingpad, vshuffle and vconst lists).  Each decides alone
which opcodes with `extra` lists it can copy (`inline.cpp:79-90` refuses the rest; `unroll-branches`
has a fixed `UNROLL_BRANCHES_LIST` buffer).  Fix: `Editor::copy_mapped(q, map, block_map)` that
copies an instruction with its lists, used by all five.

### [low] [CONFIRMED] Small helpers written per pass
`predecessor(f, b, i)`: `vir/pass/block-snapshot.h:37`, `unroll.cpp:110`, `unroll-branches.cpp:112`,
`delete-loops.cpp:57`, `vectorize.cpp:335`.  The block of a value by binary search: `unroll.cpp:134`,
`hoist-loop-addresses.cpp:45`, `register-allocation.cpp:284`, and per-value `block_of` arrays filled
again in simplify, promote, vectorize.  `block_dominates` (`vir.h:967`) again as
`natural-loop.h:19`, `pointer-inductions.cpp:43`, `induction-offsets.cpp:99`,
`simplify/load-forwarding.cpp:100`.  `location_of`: `edit.cpp:63` and `vectorize.cpp:312`.  Use
counts: `vir::uses_count` (a byte, saturating) and private 32-bit counts in `dead-values.cpp:44`,
`simplify.cpp:205`, `condition-merge.cpp:54`, `load-sink.cpp:240`, `dead-params.cpp`,
`address-sink.cpp:178`.  Fix: put the first three in `vir.h` (`block_predecessor`,
`value_block`), give `uses_count` a 32-bit form.

### [low] [CONFIRMED] Four analyses of "which bits of this value are known"
`vir/known-bits.cpp` (the lattice, one user: `redundant-extensions.cpp:107`), `vir/facts.cpp:90`
(`value_possible_bits`, a depth-bounded tree walk), `vir/facts.cpp:136` (`value_leading_zero_bits`,
the same for i64), `arch/x64/vir/folds.cpp:~850` (`vir_upper_half_is_clear`, through block
parameters).  The x86-64 lowering asks the tree walks while the lattice answers the same question
for every value in one sweep.  Fix: the lowering calls `known_bits_compute` once per function and
the two tree walks go.  (`codegen/known-bits.cpp` is not a fifth: it works on the AST for arm64's
inline-asm immediates only, and is misplaced in the generic directory.)

### [low] [CONFIRMED] The escaping-slots array reserved four times
`vir/alias.cpp:120`, `vir/pass/overwritten-stores.cpp:124`, `vir/pass/merge-stores.cpp:488`,
`vir/pass/lane-moves.cpp:772`, `simplify.cpp:50` each reserve `VIR_MAX_SLOT` bytes for the result of
`alias::slots_escaping`.  Fix: all take `alias::slots_escaping(f)`'s buffer (one that carries the
`copies_followed` variant).

## ARCHITECTURE

### Largest files and functions

| File | Lines | | Function | Lines |
|---|---|---|---|---|
| `vir/pass/vectorize.cpp` | 4522 | | `codegen/vir/lower-asm.cpp:787 virbuild_asm_operands` | 744 |
| `vir/register-allocation.cpp` | 3928 | | `vir/parse.cpp:1555 parse_insn` | 566 |
| `codegen/vir/lower-value.cpp` | 3712 | | `vir/interpret.cpp:1535 Machine::step` | 513 |
| `vir/parse.cpp` | 3021 | | `codegen/vir/lower-call.cpp:117 virbuild_classify` | 423 |
| `vir/interpret.cpp` | 2526 | | `vir/print.cpp:558 print_insn_append` | 388 |
| `codegen/vir/lower-call.cpp` | 2166 | | `vir/register-allocation.cpp:2658 alloc_insn_assign` | 372 |
| `vir/pass/simplify/rules.cpp` | 1961 | | `codegen/vir/lower-call.cpp:1264 virbuild_call` | 365 |
| `vir/verify.cpp` | 1836 | | `vir/pass/simplify/value-numbering.cpp:481 insn_number` | 335 |
| `codegen/vir/lower-asm.cpp` | 1561 | | `codegen/vir/lower-call.cpp:1638 virbuild_params` | 327 |
| `codegen/vir/pass-table.cpp` | 1404 | | `vir/register-allocation.cpp:2311 alloc_block_enter` | 320 |
| `vir/vir.cpp` | 1374 | | `vir/slot-colouring.cpp:93 slot_colour` | 278 |
| `vir/pass/slot-promotion.cpp` | 1367 | | `vir/register-allocation.cpp:769 alloc_liveness_sweep` | 276 |
| `include/vir/vir.h` | 1264 | | `vir/pass/vectorize.cpp:1028 insn_classify` | 268 |
| `vir/pass/unroll.cpp` | 1238 | | `vir/vir.cpp:904 canon_sweep` | 243 |

(function sizes by a brace count over column-0 definitions; +-5 lines.)  `pass-table.cpp` is three
files in one: the table (750 lines), the `-fvir-passes` switch and its counters (350), and the
`-fvir-dump-after` namer (150).

### [high] [CONFIRMED] The pipeline is 105 rows, 43 of them reruns, ordered by five interacting flags
`codegen/vir/pass-table.cpp:136-753`.  62 distinct passes; `simplify` is 11 rows, `slot-copies` and
`dead-stores` 4 each, `promote`, `unroll`, `lane-moves`, `hoist-loop-loads` 3 each, twelve more
twice.  At `-O2` arm64 runs 86 rows (67 unconditional), x86-64 100 (80 unconditional).  Each rerun
row exists because a later pass re-creates what an earlier one cleans (`-again`, `-joined`,
`-freed`, `-moved`, `-merged`, `-folded`, `-narrowed`, `-factored`, ...), and each was added for one
program's pattern (the comments name a `std::initializer_list`, a lambda's closure, "a selection loop
over a 3-entry cluster").  Which row a conditional row asks about is decided in
`pipeline.cpp:150-185` by `IfPreviousChanged`, `PassesLast`, `TargetX64`, `TargetAsked` and
`WithPrevious` together; reading one row's condition means replaying the flags of the rows before
it (TODO.md R24-14 already lists two rows where the result is wrong).  Harm: compile time grows
with every fix (each unconditional row walks the function at least once), and no one can say what
removing a row costs.  Smallest step that pays: replace the "previous changed" chain by an explicit
dirty set per row (`.after = {"promote-again", "slot-halves"}` or a bit mask of facts: slots
changed, control flow changed, constants appeared) and let the driver run a cleanup pass when one
of its inputs is dirty; then delete the rows that are only reruns.  The cost itself is KNOWN
(doc/PLAN-vir-passes.md P10); the row structure as the cause of growth is not recorded.

### [medium] [CONFIRMED] Shared passes know the target, against PLAN-vir-passes.md "Target opcodes"
- `vir/pass/simplify/lanes.cpp:206-212` reads an `Op::X86` instruction's code as pand/por/pxor
  (codes looked up by mnemonic at `vir/pass/simplify.cpp:127-133`); `vir/pass/simplify/rules.cpp:1763`
  dispatches on `Op::X86`; `vir/pass/load-sink.cpp:287` takes `X86` with `a == b` to be a constant.
- `vir/pass/vectorize.cpp:1922-1933, 2001-2017, 2119-2121` builds x86 instructions by mnemonic
  (`punpckldq`, `psubusw`) through `PassContext::x86_operator_code` (`include/vir/pass.h:124`).
- `f->target == Target::X8664linux` decides behaviour in `aggregate-copy.cpp:886`,
  `hoist-loop-values.cpp:220-224`, `address-clone.cpp:325`, `if-conversion.cpp:404`,
  `wide-stores.cpp:161`, `pair-stores.cpp:116`, `merge-stores.cpp:143`, `simplify.cpp:126`.
- `hoist-loop-values.cpp:218-224` hard-codes register counts (`{11, 12}`, `{24, 26}`, with calls
  `{5, 0}`, `{9, 7}`): a fact of the lowering's `TargetRegisters`, guessed downstream.
`VirPassTargetFacts` (`pass.h:135`, "there is no such table yet") was meant for this.  Fix: a
`vir::TargetFacts` record in `PassContext` (allocatable and call-saved registers per class,
unaligned vector stores, selects cheap or not, the three bitwise operator codes) filled by the
target; the passes read it instead of `f->target`.

### [medium] [CONFIRMED] Scratch arrays shared by index and by convention
`include/vir/pass.h:14-16` lets a pass use `f->scratch`, `Context::auxiliary` and `Context::bs[]`
"between its calls to an analysis's getter".  In fact `auxiliary` is `Editor::map`
(`edit.cpp:14`), `bs[0..5]` are `cfg_build`/`dominators_build`/canon's and `bs[6..11]` are
`dominators_semi_nca`'s work arrays (`vir.cpp:792`), and passes pick `bs[6]`, `bs[7]`, `bs[8]`,
`bs[10]` by number for data they hold across `Editor` use (`loop-bases.cpp:266,294`,
`hoist-loop-values.cpp:303-306`, `narrow-parameters.cpp:151,173`, `merge-stores.cpp:502`,
`unroll.cpp:836`, `vectorize.cpp`); seven passes use `auxiliary` for their own data and then
construct an `Editor` (`address-sink.cpp:236/268` says so in a comment; `load-sink.cpp:240/324`,
`increment-sink.cpp:205/221` rely on not reading it afterwards).  Nothing checks any of it: a
`dominators_build` or an `Editor` added in the middle of such a pass corrupts its data silently.
Fix: named accessors (`context.block_scratch(BlockScratch::LoopMarks)`) with, in checked builds, an
owner tag that `dominators_build` and `Editor::Editor` assert is free.

### [low] [CONFIRMED] Dead fields, flags and stale texts
- `vir::Block::depth` (`vir.h:467`) is written by no one and read by no one; `Block::pad` is the
  builder's flag word (`VIRBUILD_BLOCK_WRITES`, `VIRBUILD_BLOCK_UNFILLED`, `pipeline.cpp:44,100`).
- `VirBlockFlagLoop` (`vir.h:371`) is set only by the parser and read only by the printer.
- `PassInfo::needs` and `PassInfo::flags` are never read (`pass-list.cpp`: 63 rows fill them);
  `keeps` is 0 on all but four rows, so the analyses check checks almost nothing.
- `VirbuildPassFlagFixedPoint`, `VirPassTargetFacts`: KNOWN, TODO.md R24-15.
- `PassContext::budget` is read by three passes; `VirInsnFlagInb` "reserved".
- Stale: `codegen/vir/builder.h:25-27` and `pass-table.cpp:959` ("falls back to the direct
  emitter"), `builder.h:6` (`codegen/vir/a64.c`), `vir.h:2` ("used at -O2").  AGENTS.md's
  `src/codegen/vir/` paragraph (`preir.h`, `ssa-construction.cpp`, `to-vir.cpp`, `pipeline.cpp` as
  pre-IR passes), `vir/inline.cpp` "today of the directly built C++ functions", `bench/vir-*.py`,
  vccd and `src/server/` describe a tree that no longer exists.
- `vir/pass-list.cpp:377-445, 525`: locals named `vir_alloc_checker` and
  `vir_alloc_check_failure_add` in the analyses check: a mechanical rename hit the wrong names.

### [low] [CONFIRMED] The table's rows find their pass by a hand-counted length
`pass-table.cpp:147` and 90 more: `vir::pass_find("slot-forwarding", 15)`.  A wrong count or name
gives `.vir = nullptr` with `.run = nullptr`, and `virbuild_pass_call` (`pass-table.cpp:1041`) then
calls a null pointer the first time the row runs; the consistency loop at `pass-table.cpp:911`
skips rows without `.vir`.  Fix: `pass_find(std::string_view)` and a start-up check that every row
has `.vir` or `.run`.

### [low] [CONFIRMED] A callee measured for inlining is optimized, thrown away and built again
`codegen/vir/build-attempt.cpp:439-465`: for a callee whose cost is between the unconditional
limit and 1000, the function is loaded, inlined into and run through the table from `canon` to
`if-conversion` (about half the rows) only to count instructions.  KNOWN as an open point
(doc/PLAN-vir-inline.md:30, "would pay the measure back").

## OWNERSHIP

### [medium] [CONFIRMED] 38 thread-locals in 24 files, none scoped by `ContextScope`
`vir::ContextScope` (`vir.cpp:90`, used by `frontend/rust/evaluate.cpp:85,313`, `objects.cpp:330`,
`lower-statics.cpp:467`) swaps the thread's `vir::Context` so that "one [function] may be built
while another is not finished" (`vir.h:905`).  It does not swap the pass and allocator state that
lives beside it: `register-allocation.cpp:57` (`Actx`), `loops.cpp:24`, `simplify.cpp:56`,
`slot-promotion.cpp:118`, `vectorize.cpp:136`, `alias.cpp:120` (the buffer `slots_escaping(f)`
returns), `block-snapshot.h:14`, and 17 more.  Today the inner functions are built and interpreted,
not optimized, so it holds; the first inner function that runs a pass or the allocator while the
outer one is inside one corrupts the outer's state with no check.  Smallest fix: move the passes'
arrays into `vir::Context` (one struct of lazily reserved arrays), which `ContextScope` already
swaps; that also gives one place to release them (MEMORY).

### [medium] [CONFIRMED] `alias::slots_escaping(f)` returns a thread-local buffer as the analysis
`vir/alias.cpp:118-127`.  The pointer is kept in pass state (`load-sink.cpp:242`, the simplifier's
`escaped`) while the pass edits; any second call on the thread (another helper, an inner function)
overwrites what the first caller still reads, and nothing ties the buffer to `f`'s slot numbering
(`virbuild_pass_slots_drop_unused`, `pass-table.cpp:65`, renumbers slots between rows).  Fix: the
caller passes the array (the overload at `alias.cpp:88` exists) or the result carries
`f->slot_count` and a generation that the reader asserts.

### [low] [CONFIRMED] `canon` resets the constant table before it can fail
`vir/vir.cpp:962` (`constant_table_reset`) runs before the `return false` paths at 972, 995, 1002,
1073; `vir.h:1004` promises "false (function unchanged)".  After a failed canon the table describes
the half-written destination array, so a later `constant_add` on `f` makes duplicates.  Callers set
the fail flag and give the function up, so nothing observes it today.  Fix: say so in the contract
(the function is unusable), or rebuild the table on the failure paths.

### [low] [SUSPECTED] `extra` only grows through the pipeline
`vir/vir.cpp:606-640, 1142`; nothing compacts `f->extra` (`compact.cpp` does not touch it; the only
truncations are the last predecessor lists).  Every list a pass writes again (an inlined callee's
call and switch lists `inline.cpp:365-410`, an unrolled round's, predecessor lists left behind when
a pass called `extra_add` after `cfg_build`) stays until the function is done.  n = words; the limit
is 2^28.  Settle by printing `extra_count` against the words reachable from instructions after the
last row on a V8 TU.  Fix if it matters: canon copies the lists it renumbers into the other array,
as it does instructions.

### [low] [CONFIRMED] Per-TU pass counters are a global array found by linear search
`codegen/vir/pass-table.cpp:1064-1091`: `virbuild_pass_count_units` is keyed by `CodegenUnit *`
under one global mutex taken per pass call when `-fvir-passes=time` is on; an entry goes only in
`virbuild_pass_stats_print` (line 1400), so a unit that fails before printing leaves its row, and a
later unit at the same address inherits its counts.  Developer option only.  Fix: the counters as a
field of `CodegenUnit`.

## PERF

### [high] [KNOWN] Every changing pass rebuilds dominators and copies the whole function
`vir/edit.cpp:206-235` -> `vir.cpp:904`.  doc/PLAN-vir-incremental-canon.md (10% of a V8 TU in
`canon_dominated`, 4% in `dominators_build`, 22k `finish` calls per TU) and
doc/PLAN-vir-passes.md P10.  Not elaborated.

How often each analysis is built for one function at `-O2`, from reading the table and the passes
(n instructions, B blocks, E edges, D debug values):

| Analysis | Built | Cost each |
|---|---|---|
| canon (two sweeps, constant table rebuilt) | once per row that changed something, more for passes that loop (`delete-loops` per loop, R24-10; `simplify` up to `budget` = 4 rounds x 11 rows) | O(n + D) and 16n bytes copied |
| dominators (semi-NCA) + reverse postorder | once per `Editor::finish` (never kept: `finish` invalidates first, `edit.cpp:217`), plus once per pass that asks after a `function_compact`/in-place pass | O(B + E) with 12 scratch arrays |
| CFG (predecessor lists) | canon leaves `VirValidDom` but not `VirValidCfg` (`vir.cpp:1144`), so every pass that asks after a change rebuilds: 35 call sites in 27 pass files, about 40 of the 86-100 rows | O(B + E) + `successors_build` |
| use counts | privately in about ten passes, most of them on entry | O(n) |
| escaping slots | `alias::slots_escaping` in about 12 passes (30 files include `alias.h`) | O(n) |
| loops | per pass, per header (`LoopFinder::find`), the allocator's `loops_build` once | O(loop) per header |
| known bits | once (`redundant-extensions`) | O(n x sweeps) |
| `Editor` construction | once per changing row | O(n) for the map, + 4n + 12D bytes cleared with `-g` (`edit.cpp:18-26`) |

So a function pays roughly 70-80 full walks when nothing changes and two to three more per row
that changes.

### [medium] [CONFIRMED] With `-g`, `Editor::block_restart` scans every debug value per block
`vir/edit.cpp:36-42`: each restart loops over all `old_debug_value_count` records to find those in
the block's range; `debug_values_none` (`edit.cpp:176`) and `vir::debug_values_forget`
(`vir.cpp:445`, called per rewritten instruction from `simplify/rules.cpp`) do the same.  Passes
restart blocks in a loop over all blocks (40 files call it).  n = B x D per pass: a `-g -O2` function
of 20k blocks and 30k debug values is 6e8 steps per changing row.  The records are sorted by
`before` and `debug_value_first` (`vir.cpp:858`) is the binary search.  Fix: use it in all three
(two lines each); `debug_values_forget` needs an index by value or a deferred sweep.

### [medium] [KNOWN] `motion_apply` walks all values once per preheader
`vir/pass/loop-motion.h:99-108`; TODO.md:841.

### [medium] [KNOWN] `delete-loops` canonicalizes per loop; slot colouring is O(n x slots / 64) memory
TODO.md R24-10, R24-13.

### [medium] [SUSPECTED] `value_leading_zero_bits` at depth 24 is exponential on shared operands
`vir/facts.cpp:153-159` recurses into both operands of `and`/`or`/`xor` with no memo;
`arch/x64/vir/folds.cpp:867` asks with depth 24 for every `trunc` it lowers.  An expression DAG where
both operands lead back to one value (`x ^= x >> k` chains: bit mixers, bitsliced code) costs 2^depth
calls: 16 M per query at 24 levels.  `value_possible_bits` has the same shape at depth 8 (256).
Settle with a function of 24 `x = x ^ (x >> 1)` lines followed by `(uint32_t)x`.  Fix: answer from
`known_bits_compute` (DUPLICATION), or cap the nodes visited, not the depth.

### [medium] [CONFIRMED] The inliner recomputes each callee's facts per call site and round
`vir/inline.cpp:487-548`: for every call in the caller, `expanded_size` (up to 4096 callee lookups,
each scanning the callee, `inline.cpp:464-485`), `calls_symbol`, `shape_of` and `site_matches` (which
for a `multi` result scans all of the caller for `proj`, `inline.cpp:185-192`) run again, in each of
up to 64 rounds (`build-attempt.cpp:192`); the round also mallocs 512 `Site`s and a value map
(`inline.cpp:625, 640`) against "a pass does not allocate".  n = calls x (callee size + callees
reached).  Partly KNOWN (doc/PLAN-vir-inline.md:40 names `sites_find` and `expanded_size`).  Fix: a
per-callee record (shape, expanded size, return types) cached beside `inline_cost` in the prebuilt
function table.

### [low] [CONFIRMED] The C builder's frame slots are found by linear scan
`codegen/vir/lower-memory.cpp:240-258` (`virbuild_slot`: filters all active slots per hand-out) and
`:269-280` (`virbuild_slot_find`: scans them per frame access).  n = active slots x frame accesses;
a generated C function with 2,000 locals and 100k accesses is 2e8.  C walker only (legacy).  Fix:
keep `active_slots` sorted by offset and bisect.

### [low] [CONFIRMED] A wrapped stamp clears 1 GiB
`vir/register-allocation.cpp:2319-2322`: when `bgen` wraps (2^32 blocks on one thread),
`memset(ax.sst, 0, VIR_MAX_INS * 4)` touches the whole reservation, which then stays resident.
Fix: clear `f->insn_count` entries of the largest function seen, or a 64-bit stamp.

## MEMORY

### Records

| Record | Bytes | Fields | Note |
|---|---|---|---|
| `vir::Insn` (`vir.h:429`) | 16 | op 1, type 1, flags 2, a, b, c 4 each | fine |
| `vir::Block` (`vir.h:462`) | 36 | 11 fields | `depth` (2) unused, `pad` (2) is the builder's flags; 20 of 36 bytes are cached analyses (predecessors, dominators) |
| `vir::Slot` | 24 | size 8, align 4, flags 4, hint 8 | fine |
| `vir::Location` | 8 | | run-length |
| `vir::DebugValue` | 32 | 4 words + a 16-byte `Insn` | `sequence` exists only for one sort |
| simplifier `ValueEntry` (`simplify-internal.h:24`) | 36 | | 3 per value reserved |
| allocator, per value (`register-allocation.cpp:57-116`) | about 130 | 27 `uint32_t` arrays, one `uint64_t`, 10 bytes | touched for every value of every function |

### [high] [CONFIRMED] Per-thread reservations are sized at the format's limits and never given back
Every array is `port::vreserve`d once per thread at `VIR_MAX_INS` (2^28) / `VIR_MAX_BLK` (2^24)
entries and no file under `src/vir` or `src/codegen/vir` calls `port::vaddress_drop`.  Address space
per compiling thread, my sums from the code (not measured):
- `vir::Context` (`vir.cpp:42-86`): insns 2 x 4 GiB, blocks 2 x 0.6, locations 2 x 0.5, debug values
  2 x 0.5, debug anchors/joins 1 + 1, slots 0.4, extra 1, scratch 1, auxiliary 1.06, successors 1,
  12 block arrays 0.77, constant tables 0.26: about 19 GiB, and a second one per thread that ever
  entered a `ContextScope` (`vir.cpp:93`).
- the allocator (`register-allocation.cpp:121-235`): 27 GiB of per-value words, `pv/pr/ps` 16 + 4 +
  4 GiB, `stk`, `ostk`, `opr` 4 GiB each, `edit` 12 GiB, `move` 16 GiB, `pm` and `edge` about 9:
  about 110 GiB.
- the simplifier (`simplify.cpp:63-102`): `value_entries` 3 x 2^28 x 36 B = 29 GiB, `value_table`
  8, `table_log` 6, `constant_table` 4, `original` 4, nine per-value arrays 9: about 60 GiB.
- the vectorizer's `Info` per value, promote, slot-copies, condition-merge, lane-moves,
  slot-forwarding, aggregate-copy, slot-address-loads, hoist-loop-values, block-order,
  block-snapshot, trivial-parameters: another 30 GiB or more.
That is over 200 GiB of address space per thread; `port/task.cpp:35` allows 512 threads, and 512 x
200 GiB is the whole 47-bit user space.  The pages are mapped where touched, so resident memory is
what matters more: a thread that once compiled a function of n instructions keeps about 0.3-0.5 KB
x n resident for the life of the process (32 B/insn in the two instruction arrays, about 130 in the
allocator, up to about 200 in the simplifier's tables, the rest in passes): 1M instructions
(the size TODO.md R24-13 quotes) is 300-500 MB per thread that never returns, in `vbuild`'s
in-process compiles and `v++ --batch`.  This is against the stated goal (reservations and use at
most clang's).  Smallest fix: after a function above a threshold (say 256k instructions), walk one
list of the thread's reservations and `vaddress_drop` each past a keep size, as
`port/job-regions.h:168` does for job regions; that needs the arrays registered in one place (the
OWNERSHIP finding on thread-locals).  SUSPECTED for the 512-thread exhaustion (settle: how many
task threads run codegen at `-j 64` and what `vaddress_reserve` does when the zone is full).

### [medium] [SUSPECTED] The interpreter recurses natively to 2000 calls with a 513-line `step`
`vir/interpret.cpp:2256-2300` (`call_function`, `deepest = 2000`) -> `run_blocks` ->
`Machine::step` (`interpret.cpp:1535`, 513 lines) -> `call_function`.  The comment says "a frame of
it is small"; three native frames per interpreted call have to stay under about 4 KB together for
2000 levels to fit the default 8 MB stack, and nothing consults `port/stack-guard.h`.  The Rust
front end's compile-time evaluation runs it on user recursion.  Each call also
`calloc`s `insn_count + 1` `Value`s for the callee (`interpret.cpp:2232`), so a recursive
evaluation costs O(callee size) per call whatever it executes.  Settle by `-fstack-usage` on
`interpret.cpp`.  Fix: check the stack guard in `call_function`; allocate frames from one growing
pool.

### [low] [CONFIRMED] The allocator and the inliner malloc per function beside their reservations
`register-allocation.cpp:3412-3441` (ten arrays per function with two spill slots or more),
`:3621` (4 bytes per instruction), `inline.cpp:596, 625, 640`, `build-attempt.cpp:299`,
`slot-colouring.cpp:126`.  On a failed malloc `alloc_spill_slots_share` and `alloc_stores_hoist`
return quietly (`:3415`, `:3624`) instead of `common::out_of_memory`, so the generated code depends
on whether memory was short ("one failure path").  Fix: reserve like the rest, or fail.

## BUGS

### [medium] [CONFIRMED divergence, SUSPECTED effect] `alias::integer_constant` reads `i32 -1` as 4294967295
`vir/alias.cpp:31-38` returns `b | c << 32` for any `iconst`; SPEC-vir.md:233 fixes `c` = 0 for
i32, and the private copies (`unroll.cpp:410`, `if-conversion.cpp:49`, `condition-merge.cpp:74`,
`vectorize.cpp:300`) sign-extend.  Callers that take an i32 operand through the shared one:
- `vir/pass/delete-loops.cpp:223` (`advances`) and `:386` (`loop->step != 1 && loop->step != -1`):
  an i32 counter stepped by `add p, -1` has step 4294967295: never "one", and its sign is wrong for
  `ends` (`:232-256`: `Sgt`/`Sge`/`Ugt` need `step < 0`).  As far as I read `ends`, the wrong sign
  only makes it answer "no" (or "yes" under `nsw`, where overflow is UB either way), so the effect
  is a countdown loop on `int` that is not deleted, not a miscompile.
- `vir/pass/step-compare.cpp:50`: `*constant > INT32_MAX` rejects an i32 step of -1, the `n-- > 0`
  the pass is for, unless the builder writes it as `sub p, 1`.
- `vir/pass/unroll-branches.cpp:232, 241, 275, 450`: bounds and starts of i32 counters.
  `compare_constants` (`known-bits.cpp:351`) re-extends by type, which hides it where the value only
  goes there; `:275` reads a step `s`.
Settle with `for (int i = n; i > 0; i--) {}` at `-O2 -fvir-dump-after=delete-loops` and the same
for `step-compare`.  Fix: sign-extend by type in `alias::integer_constant` (the DUPLICATION fix).

### [low] [SUSPECTED] The inliner's whole-array walks also visit dead copies
`vir/inline.cpp:590, 601` (`called_variables_resolve`) walks `[f->constant_count, f->insn_count)`,
not the blocks.  If it runs between rounds while the function is not canonical (I did not settle
when it is called against the canon of a round), the range holds the dead copies of restarted
blocks: line 617 then rewrites a call's callee in a dead copy (harmless) and `through_variable` can
be set by a dead call (costs a calloc and a walk).  No wrong code found; walking the blocks, as
`sites_find` does, removes the question.

### [low] [CONFIRMED] The comment at `pass-table.cpp:319-324` and the flags disagree
`slot-copies-merged` ("... and copied whole": after `merge-slot-stores`) is `IfPreviousChanged`, but
`last` at that point is the OR of `slot-forwarding-joined`, `overwritten-stores-early`,
`slot-copies-again` and `merge-slot-stores` (`WithPrevious` chain, `pipeline.cpp:176-180`), so it
also runs when only forwarding changed.  Costs a pass, changes no code.  Same family as R24-14.
