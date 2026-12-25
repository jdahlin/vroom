# VIR-PASSES review (Skia speed parts 1-4, 2026-12-24)

Tree read: /source/vroom/.claude/worktrees/review-2026-12-24 (c08a8e4ac0). Paths relative to `src/`.
Read-only; nothing was built or run. Line numbers are of the current tree.

## Pass table facts (codegen/vir/pass-table.cpp, vir/pass-list.cpp)

- Registry (vir/pass-list.cpp:29-349): 64 rows (63 passes + `compact`). 57 of them declare `needs = 0, keeps = 0`.
  Only `compact`, `dead-stores`, `redundant-extensions`, `cold-blocks` keep anything.
- Compiler table (codegen/vir/pass-table.cpp:136-748): 105 rows. Rows that run a pass a second or later time:
  simplify x11 (simplify-peeled, simplify, -branches, -again, -freed, -narrowed, -merged, -unrolled, -folded, -moved, -factored),
  slot-copies x4 (slot-copies, -simplified, -again, -merged), dead-stores x5 (dead-stores, -joined, -again, -moved + required),
  promote x3 (promote, -again, -freed), lane-moves x3 (+ -late, -joined), unroll x3 (unroll, -converted, -folded),
  hoist-loop-loads x3 (-early, plain, -rotated), slot-forwarding x2, overwritten-stores x2, merge-slot-stores x2,
  vector-constants x2, unroll-branches x2, join-blocks x2, trivial x2, dead-params x2, hoist-loop-constants x2,
  hoist-loop-values x2, address-offsets x2, address-sink x2, x86-vector-elements x2.
  43 of 105 rows are repeats; 61 distinct passes are run.

- What a row costs: there is no analysis manager. `PassInfo.needs/keeps` exist but 57 of 64 passes say 0/0; each pass
  calls `vir::cfg_build` / `dominators_build` itself (cached in `f->valid`), and every pass that edits ends in
  `Editor::finish()` = `vir::canon` (whole-function renumber, constants re-hashed, blocks reordered, analyses dropped).
  Nothing else is cached between rows: slot escape (`alias::slots_escaping`, a walk of every operand of every
  instruction) is recomputed by ~20 passes, ~40 times per -O2 function counting repeated rows (simplify's
  load-forwarding alone 11 times); `uses_count` is a calloc + full walk in each pass that wants it; loops are found
  again by every loop pass (see VP-D3).
- Rows that exist because an earlier row's output is not what a later one accepts (not because of new information):
  the whole "one width per slot" family in front of each `promote` (slot-copies x4, overwritten-stores-early,
  merge-slot-stores x2, pair-loads, slot-halves, vector-elements, vector-constants, lane-moves) - see VP-A1;
  `trivial-promoted`/`trivial-again` (promotion leaves one-value parameters); `dead-stores-joined/-again/-moved`
  (forwarders leave dead stores; no general DCE between rows, so wide-stores carries its own, wide-stores.cpp:134);
  `address-offsets-unrolled`, `dead-params-again`, `hoist-loop-constants-again`; `shift-counts` then `canon`
  ("after every rewrite of the simplifier, which expects a count of the shifted value's type").

## Findings

### 1. DUPLICATION

**VP-D1 (high) Three block-local store mergers with one copied scaffold: merge-stores, pair-stores, wide-stores.**
Commits ce4978d993, c0ee8e4504/a979b5cd94, 31b16760e9/778a43ecf1. vir/pass/merge-stores.cpp:265-306 (`Merger::block`),
vir/pass/pair-stores.cpp:122-168 (`block_pairs`), vir/pass/wide-stores.cpp:75-118 (`block_pairs`). All three walk a
block, keep a small array of pending stores, end the run on the same stanza
(`effects != VirEffectP || in.op == Op::X86` at merge-stores.cpp:276, pair-stores.cpp:133, wide-stores.cpp:86; a volatile
access), ask `accessed_bytes`/`may_overlap`, mark instructions in `f->scratch` (each with its own GONE/JOINED/MERGED
numbering) and then rebuild every block of the function through an Editor. They differ only in what counts as a
mergeable neighbour (constants or one value; two 8-byte lanes; two 16-byte halves of one vector). merge-stores and
pair-stores are consecutive rows (pass-table rows "merge-stores", "pair-stores"). Harm: three walks + up to three canons
where one would do; a fix to the "what ends a run" rule must be made three times (the X86 special case already was).
Fix: one pass with one pending table and three `pays` rules. CONFIRMED.

**VP-D2 (high) memcpy -> loads and stores is written three times.**
Commits 3b93436f70 (slot-copies), ce4978d993 (merge-stores). vir/pass/aggregate-copy.cpp:910-947 (`copy_splits`/`copy_split`,
older, up to 32 bytes, pieces 8/4/2/1), vir/pass/slot-copies.cpp:497 (`copy_replace`, typed pieces), vir/pass/merge-stores.cpp
`copied_whole`/`is_whole_copy` (8 or 16 bytes into or out of a private slot). Each has its own eligibility rule
(pinned, private, widths of the slot's loads) and its own alignment-flag arithmetic. merge-slot-stores doing a copy split
is also why `slot-copies-merged` exists as a row. Harm: the decision "is this copy better as register moves" has three
owners that disagree (aggregate-copy splits to i64 pieces what slot-copies would have typed as floats, depending on row
order). Fix: slot-copies owns it; the other two call it or lose the case. CONFIRMED.

**VP-D3 (high) Loop shape, counter and trip count are recognised privately by each loop pass.**
vir/pass/unroll.cpp:58 (`Loop`: first/step/narrow/trips; `unroll_trips` :474, `moving_trips` :592 added by bcfb51b1e4,
5e97dd39c1), vir/pass/unroll-branches.cpp:66 (`BranchLoop`: the same fields; `loop_trips` :210), vir/pass/loop-rounds.h:77
(`LoopRounds::find/trips`, ca877c8ce4, for unroll-two and unroll-counted), vir/pass/induction-offsets.cpp:65 (`Counter`,
`ind_counter` :445), vir/pass/pointer-inductions.cpp:37/67, vir/pass/step-compare.cpp:44-118 (edd0aa39e2), vectorize.cpp's
own State, delete-loops.cpp:41. Loops themselves: `LoopFinder` (pass/natural-loop.h), `loops_note` (pass/accessed-bytes.h:58,
31b16760e9: "a block with a predecessor >= itself heads a loop up to that predecessor"), simplify/load-forwarding's
retreating-edge ranges, and `vir::loops_build` (vir/loops.cpp, the allocator's forest). Four definitions of "the loop of
this block", at least seven of "the counter and its step". Yesterday added four of them (loop-rounds.h, step-compare,
loops_note, moving_trips) instead of extending LoopFinder. Harm: the passes disagree on which loops they see (range
loops vs natural loops with one preheader), every pass re-derives the counter after the previous one rewrote it, and
rules such as "a narrow counter extended each round" exist in two of seven. Fix: one loop analysis (forest + per-loop
counter {parameter, start, step, bound, compare, trips}) cached under a `VirValidLoops` bit. CONFIRMED.

**VP-D4 (medium) Slot escape / exposure computed by six private walks beside alias::slots_escaping.**
vir/pass/slot-copies.cpp:132 `uses_find` (3b93436f70; differs from `slots_escaping(copies_followed=true)` only in taking
any memset and any memcpy), vir/pass/slot-address-loads.cpp:215 `exposed_find` (SPEC 6.4 based-on closure),
vir/alias.cpp `pointers_describe`/`address_is_kept` (a240d1c5ee, for the result pointer), vir/inline.cpp:552
`single_stores_find` (380ce075ff), aggregate-copy.cpp `SlotUses`, codegen/vir/build-attempt.cpp `virbuild_address_taken`.
Also three passes keep their own 16 MiB thread_local `escaped` reservation instead of alias.cpp's (lane-moves.cpp:772,
merge-stores.cpp:488, overwritten-stores.cpp:124) because the shared buffer is "until its next call". Harm: the
definitions differ in small ways (non-zero memset, volatile, memcpy of unknown length), so "private slot" means
something slightly different per pass. Fix: one `SlotFacts` per function (escaped, copies-followed, exposed, narrowest
load) computed once and invalidated by Editor::finish. CONFIRMED.

**VP-D5 (medium) "Last stores to a private slot's bytes in this block" tracked by six passes.**
slot-forwarding.cpp:46-92 (`Entry` table, 64), pair-loads.cpp `Pieces` (128; 3b93436f70), overwritten-stores.cpp:47
`Pending` (32), vector-constants.cpp:34/113 `KnownBytes`/`Slots` (56f0df31e3), lane-moves.cpp:65-91 `Origin`/`SlotBytes`
(f34b95312e), include/vir/vector-elements.h `Elements`, and simplify's value numbering. pair-loads is slot-forwarding
for a load wider or narrower than the store; vector-constants is vector-elements for constant lanes; lane-moves follows
the same bytes one level finer. Each has its own table size and its own invalidation rule on a write. Fix: slot-forwarding
tracks bytes (value, byte offset in value) and offers "what are bytes [o, o+n) of slot s here"; the others become
consumers that only decide how to build the value. CONFIRMED (overlap); the merge is a design change.

**VP-D6 (low) 17 private "is v an integer constant" helpers; 3 "a dominates b".**
alias::integer_constant exists (include/vir/alias.h:40). Private copies added yesterday: constant-division.cpp:167,
demanded-bytes.cpp:44, step-compare.cpp:44, switch-values.cpp:195, loop-accesses.h:44 (`hoist_constant`), loop-rounds.h:20
(`round_constant`), halves.h `is_constant`; older: address-clone.cpp:152, address-offsets.cpp:22, condition-merge.cpp:74,
factor-sums.cpp:54, if-conversion.cpp:49, induction-offsets.cpp:85, pointer-inductions.cpp:50, unroll.cpp:410,
vectorize.cpp:300. Dominance: induction-offsets.cpp:95, pointer-inductions.cpp:43, natural-loop.h:19 beside
vir::block_dominates. `lane_of` (pair-stores.cpp:59) is `HalfBuilder::vector_of` (halves.h:72) without the editor.
Fix: delete them for the shared ones. CONFIRMED.

### 2. ARCHITECTURE

**VP-A1 (high) Scalar replacement is spread over ~10 passes and 25 rows because `promote` only takes a slot with one
width per field.** Commits 3b93436f70, c0ee8e4504, 3a9affe083, ce4978d993, f86bcdd15c (slot-lanes, added then removed
the same day by e1e00986e7), a7f9306f86, 67f6f6e67c, efc5b33429, 1f2f132f13, e1e00986e7. Rows (pass-table.cpp): slot-copies,
promote, trivial-promoted, slot-forwarding, dead-stores, ..., slot-copies-simplified, aggregate-copy, vector-constants,
vector-elements, x86-vector-elements, slot-address-loads, slot-forwarding-joined, dead-stores-joined,
overwritten-stores-early, slot-copies-again, merge-slot-stores, slot-copies-merged, lane-moves, pair-loads, slot-halves,
promote-again, trivial-again, simplify-again, merge-slot-stores-freed, promote-freed, simplify-freed,
vector-constants-again, dead-stores-again. Each pre-pass rewrites accesses so that the slot has "one width"
(slot-copies.cpp header, slot-halves.cpp header "get one width, so that promote makes values of them",
merge-stores.cpp "a slot of one width is promoted", overwritten-stores "the slot then has one width"), and slot-promotion
itself grew two special field kinds the same day ("mixed" integers; a 16-byte vector with lane parts, e1e00986e7,
slot-promotion.cpp "Following" :932). The rows are order-dependent on each other in both directions (slot-copies must
run before merge-slot-stores to see fields, and after it to copy the vectors it made: hence -again and -merged;
`point = bytes == 8 && fields.floats == 0x11` in slot-copies.cpp exists only to leave a case to slot-halves).
Harm: every new source shape needs a new normaliser or row (four slot-copies rows and three promote rows already);
each is a whole-function walk + canon; a slot the chain does not normalise stays in memory with no single place that
says why. Fix (the one LLVM's SROA uses): promotion partitions a private slot's bytes by its accesses and rewrites each
access to its partition's value with extract/insert/shift, taking memcpy and memset as accesses; then slot-copies,
slot-halves, pair-loads, merge-slot-stores, overwritten-stores-early and the vector-elements/-constants slot cases have
nothing left to do. CONFIRMED by reading; the redesign is a decision for the owner.

**VP-A2 (high) x86-64 cost rules and x86-only passes live in the shared `src/vir/pass/`.**
AGENTS.md: a target's own VIR passes live in `arch/<cpu>/vir/`, shared passes "never interpret target-specific codes".
x86-only rows whose pass is in src/vir/pass: lane-moves (f34b95312e), vector-constants (56f0df31e3), lane-division
(d69197d4c7), wide-stores (31b16760e9), wide-products (af5dfc3d2c), row-offsets (103a6cae0f), float-extremes, load-sink,
rotate-form, address-sink. Shared passes with x86 knowledge inline: merge-stores.cpp:110-118 (`fits_immediate`:
"x86-64 stores a sign-extended number of 32 bits without a register") applied on arm64 too, where no store takes an
immediate, so `Merger::pays` (:120-158) decides arm64 merges by x86's encoding; merge-stores.cpp:143, pair-stores.cpp:116,
wide-stores.cpp:160 test `f->target == X8664linux`; 13 such tests in 12 files of vir/pass. New opcodes are documented
"x86-64:" in the shared enum (include/vir/vir.h Vconst 110 .. Umulwide 116). Harm: arm64 gets x86's cost model where a
pass is shared and nothing where it is gated; the second target cannot be tuned without editing shared files; the
"shared" directory no longer tells what arm64 runs. Fix: a small cost interface in PassContext (store-immediate range,
widest vector, has-unaligned-pair-store) as `constant_is_pinned(bool x64, ...)` already half does; move the x86-only
passes to arch/x64/vir as `x86-operators` and `x86-vector-elements` are. CONFIRMED.

**VP-A3 (medium) New opcodes have no arm64 lowering; what keeps them away from arm64 is row flags and
`f->target` tests scattered in passes.** Vconst, Vshuffle, Vjoin, Vhalf, Fmin, Fmax, Umulwide: opcode table, verifier
(Vjoin/Fmin/Fmax through the table's masks only), printer/parser (table-driven; vconst/vshuffle own forms), interpreter:
present. arch/a64/vir: no case for any of the seven (grep: 0 hits); Vf2s, Vwiden, Vnarrow are lowered on both.
Producers not gated by a row flag: pair-loads (row FromO1, all targets) makes `vjoin`/`vhalf` through halves.h:109-130
when a load or store is wider than 16 bytes; merge-stores makes `vconst` (guarded by merge-stores.cpp:143);
simplify/lanes.cpp:284-300 folds vhalf/vjoin. On arm64 no 32-byte vector type should reach VIR, so this holds today by
the front end's behaviour, not by a check. SUSPECTED as a defect (what settles it: whether `vector_size(32)` values on
arm64 are ever typed I64x4 in VIR; if they are, pair-loads emits an opcode arm64 refuses). Fix: one
`target_has(Op)` predicate (or the verifier rejecting x86-only ops for arm64 units) instead of per-pass tests.

**VP-A4 (medium) Front end and pass table must agree, by a flag in each, that `udiv` of i16x8 is legal.**
d69197d4c7. frontend/cplusplus/vir-build/vectors.cpp passes `!r.keep_variables` (opt >= 1) to leave the division whole;
pass-table.cpp row "lane-division" is `Required | FromO1 | TargetX64` because "the lowering has no other".
Harm: a required legalisation step encoded as an optimisation row; `-fvir-passes=only=...` cannot drop it, and a level or
target for which the two conditions differ gives a lowering refusal. Fix: the x86-64 lowering (or a target legalise step
that always runs) owns the expansion; the pass then is only the constant-divisor optimisation. CONFIRMED.

**VP-A5 (medium) Pattern rules shaped on one Skia function where a general rule exists.**
- vectorize.cpp:771-800 `division_by_255` (ea887ad3e3): matches exactly `x * 257 >> 16` (constants 257 and 16 compared
  literally, :777, :790) and emits add/shift/add/shift. `(x * k) >> 16` with x and k below 2^16 is the high half of a
  16-bit product for any k: `umulhi` on i16x8 exists since d69197d4c7 (lane-division emits it; pmulhuw), one instruction
  instead of four and no special constant. As written, `x * 255 >> 16` or `* 259` in the same loop is not vectorised.
- vectorize.cpp:655 `mix_maximum`: the range of `(k - t) * a + t * b`. A sound bound, general in k, but only this
  syntactic form (three swaps tried); it belongs in known-bits / a value-range helper, not in the vectoriser.
- wide-stores: "one 16-byte vector stored twice side by side inside a loop, vector made in front of the loop"
  (wide-stores.cpp header: "Skia's memset16 to memset64"); the two-different-halves case and the non-loop case are refused
  by construction (`is_half` requires `in.b < loop`, the pair requires the same value).
- slot-copies.cpp:44 limits (PIECES_MAX 4, FIELDS_MAX 16, NARROW_MAX 8, FIELD_BYTES 64) are stated, general limits: fine.
  The commit titles show them tuned case by case in one day (four vectors -> sixteen fields -> "many bytes or halves
  whole", c4b4d62be7).
- pair-loads.cpp header: "A vector of 16 bytes of which nothing in the function writes the upper 8 is the lower 8 twice
  (skvx::float4 with only `lo` loaded)": relies on reading uninitialised bytes being free to choose; general, but the
  whole-function `never_written` scan behind a 64-scan budget (PADDING_SCANS) is the cost of having no per-slot
  written-bytes fact.
Harm: the no-project-hard-coding rule; each such matcher is dead weight for other code and hides the general rule.
Fix for the first: replace by "lshr 16 of a product whose operands fit 16 bits -> umulhi". CONFIRMED (reading);
that umulhi i16x8 is lowered on arm64 is not checked (arm64 has 2 Umulhi cases).

**VP-A6 (medium) Inlining: seven thresholds and two cost functions, coupled to a pass row by name.**
a4d4d24d48, 290b8f8e07 (and bb853dd771 of the same day, outside this list). codegen/vir/build-attempt.cpp:185-192:
INLINE_COST_MAX 30, _DECLARED_MAX 80, _ONCE_MAX 2000, _OPTIMIZED_MAX 45, _OPTIMIZED_DECLARED_MAX 65, _MEASURED_MAX 1000,
INLINE_CALLER_MAX 40000, INLINE_ROUNDS 64. vir/inline.cpp:781 `inline_cost` (as built) and :794
`inline_optimized_cost` (CALL_COST 5; "threshold" 100 +50 one block, +150/+75 vectors, folded into the returned cost;
free: ptradd, mul by 2/4/8, bitcast, symaddr, min/max select, low-lane vextract; minus params and displacements).
The walker's inliner has its own limits (doc/PLAN-vir-inline.md). The measured cost is defined as "after row
if-conversion": build-attempt.cpp:441-446 runs `virbuild_pass_row("canon")` .. `virbuild_pass_row("if-conversion") + 1`,
a strcmp lookup that returns the row count when the name is not found (then the whole table runs, silently).
"As LLVM weighs it" is approximate: LLVM's bonuses apply to the threshold at the call site, here they scale the callee's
stored cost, and the numbers are in units of VIR instructions after 49 rows, so any new row before if-conversion moves
every inlining decision. Harm: order-dependence between the pass table and inlining; two cost models that are compared
against different maxima for the same callee (:264-267: as-built cost first, measured cost only if that fails).
Fix: one cost function with a table of weights in vir/inline.cpp, thresholds beside it, the measuring pipeline named by a
row flag (`VirbuildPassFlagBeforeInlineMeasure`) not by string. CONFIRMED.

**VP-A7 (low) The inliner resolves calls through single-store slots itself** (vir/inline.cpp:552-617, 380ce075ff)
"the inliner runs before slots are values": a private mem2reg for one case. Fix: run `promote` (or slot-forwarding,
which already forwards a load of exactly a store's bytes) before a round. CONFIRMED.

### 3. OWNERSHIP

**VP-O1 (medium) Per-pass thread_local state that outlives the function and is sized for the largest function ever.**
New yesterday: slot-copies.cpp:79-82 + :529-544 (four thread_locals: `parameter_block` VIR_MAX_INS*4 = 1 GiB reserved,
`blocks_before` VIR_MAX_BLK*sizeof(Block), `slot_accesses`, `slot_fields` VIR_MAX_SLOT*32 = 512 MiB), lane-moves.cpp:770-781
(3), merge-stores.cpp:458/487-493 (3), overwritten-stores.cpp:124, alias.cpp:118, hoist-loop-values, block-order,
register-allocation.cpp `rloop`, `loop_fixed`, `loop_homes` (970957b9e3: 512 MiB + 2 x 256 MiB reserved). They are
file-scope pointers read by helper functions (slot-copies' `sources_find`, `fields_pass` read `slot_accesses`,
`blocks_before` without a parameter), valid only between two points of `slot_copies_run`; nothing resets them, so a
helper called outside the run reads the previous function's data. In vccd every worker thread keeps every pass's pages
it ever touched (reservations are MAP_NORESERVE and mapped on touch, never unmapped). Harm: stale-state hazards as helpers
get reused; RSS of a long-lived vccd grows to the high-water mark of each pass on each thread. Fix: one per-thread
scratch arena with a mark/release per pass run (the Context already has `bs[]`/`f->scratch`), passed as a parameter.
CONFIRMED (hazard); RSS effect not measured.

**VP-O2 (low) `f->scratch` and `context_get()->bs[6]` used as pass-private marks by convention.**
wide-stores.cpp:165-166 (`mark = f->scratch`, `loop_first = vir::context_get()->bs[6]`), pair-stores.cpp:218,
merge-stores (`mark`, `loop_first`). edit.h says scratch belongs to the pass "until editor_finish, which uses them all";
wide-stores keeps reading `mark[]` (written into during the edit: `mark[i] = ed.insert(...)`, :190) while the Editor is
live, which works only because Editor uses the scratch at finish. `bs[6]` is a magic index with no owner list.
Fix: named accessors (`context scratch(kind)`) or the arena of VP-O1. CONFIRMED.

(line corrections for the above: merge-stores.cpp `Merger::pays` :122, `is_whole_copy` :214, `Merger::block` :263,
`copied_whole` :430; pair-stores.cpp `block_pairs` :120; wide-stores.cpp `block_pairs` :75, `addresses_drop` :135,
target test :161.)

**VP-D7 (low) Division by a constant through a product: two derivations of one algorithm, written the same day.**
include/vir/word-division.h (d69197d4c7, 16-bit lanes) and include/vir/integer-division.h (26821a9c77, 32/64 bits, has a
`bits` parameter). Both cite Granlund-Montgomery, both have {multiplier, shift, wide}. Two passes (lane-division,
constant-division) and arch/x64/codegen/lane-operations.cpp:372 each write the instruction sequence. Fix:
`unsigned_division(d, 16)` and one emitter taking the lane type. CONFIRMED.

**VP-A8 (medium) `PassInfo.needs` is not enforced, and two passes that declare it do not ask for it.**
edff3c6208 (cold-blocks), 84bab3df5d. include/vir/pass.h:147 says of `needs` "(it calls the getters itself)";
`pass_run` (vir/pass-list.cpp:497) never looks at it. vir/pass/cold-blocks.cpp declares `needs = Cfg | Dom` and calls
neither `cfg_build` nor `dominators_build`: it builds successors itself and then reads `predecessor_count`,
`f->extra[predecessor_first + i]` and `block_dominates` (:46-55). `vir::canon` leaves `valid = VirValidDom` with every
block's predecessor list zeroed (vir/vir.cpp:1037, :1144), and none of the rows between the last editing pass and
cold-blocks (shift-counts -> canon, redundant-extensions, demanded-bytes) calls cfg_build. Then `reached_from_cold`
sees `predecessor_count == 0` and returns false: the "what only cold blocks reach" half of the pass does nothing in the
compiler, while virtest (which verifies first, so has a CFG) shows it working. Harm: a documented effect silently lost;
tests pass on a different state than production. Smallest fix: `pass_run` builds what `needs` names before `run`
(cold-blocks must then stop using bs[0]/bs[1], which cfg_build uses). CONFIRMED by reading that no getter is called;
that no CFG exists at that point is SUSPECTED (settle: assert `f->valid & VirValidCfg` at the top of cold_blocks_run
in a cxx-run pass).

**VP-A9 (low) The simplifier numbers values differently per target inside shared code.**
84ce938f5b, simplify/value-numbering.cpp `pure_key`: on x86-64 every pure operation but a compare is reused from a
dominating block; "arm64's integers stay in their block" (`!state->x64 && !floating`). No measurement for arm64 is
cited; the commit of 103a6cae0f says outright "arm64 has not been run" for its shared changes (induction-offsets,
rotate-loops). Harm: the two targets drift; arm64 keeps the weaker rule by default, untested. Fix: make it a
PassContext knob set by the target, measured on arm64. CONFIRMED.

**VP-A10 (low) God files grew.** vir/pass/vectorize.cpp 4522 lines and vir/register-allocation.cpp 3928 took +1114/-248
in the day (minima/maxima, byte rows, division by 255, shifts, float-to-int, `vectorize-rest` as a second entry point;
loop_fixed/loop_homes/room_make). "One pass per file" holds in name only: vectorize.cpp contains classification, range
analysis (`maximum_find`), code emission and the rest-loop pass. Fix: split by those four.

### 4. PERF (compile time)

**VP-P1 (high) No cached analyses: ~40 recomputations of slot escape, a canon per changing row, 11 simplifier rows.**
See "Pass table facts". n = instructions of the function; each of 105 rows is at least one O(n) scan to find out it has
nothing to do (many do `calloc(insn_count)` + `uses_count` first: step-compare.cpp:193-199 unconditionally,
loop-bases, wide-stores, null-checks), and each row that changes pays Editor ctor O(n) + dominators + map resolve +
canon. For Skia-like C++ (thousands of small functions) the constant matters more than the exponent: 105 dispatches,
a PassContext and SimplifyHost built per row (pass-table.cpp:973-998), x86 feature lookup per row. The day's own
numbers show the trend ("0.8% more compile time on SkCanvas.cpp" for one added simplify row, e082b8392e).
Fix: (a) honour `keeps` and cache escape/uses/loops under valid bits; (b) a row-level "nothing to do" summary per
function (has memcpy / has vector / has loop / has slot) computed once by canon so that most rows return before their
scan; (c) fold the store mergers (VP-D1) and the slot normalisers (VP-A1). CONFIRMED by reading; not measured here
(`-fvir-passes=time` exists for it).

**VP-P2 (medium) Every "unsure" function of the unit is optimized twice.**
bb853dd771 + a4d4d24d48 + 290b8f8e07. codegen/unit-emit.cpp:317-326: before code generation, every symbol s of
`prebuilt_functions->symbol_span()` whose as-built cost is in (30 or 80, 1000] and that is not noinline is run
through rows canon..if-conversion (49 rows; was ..simplify-again, extended by 290b8f8e07) to get a number
(build-attempt.cpp:441-463), whether or not any call site of it exists; the result is thrown away and the function is
compiled again from its prebuilt form when emitted. n = functions of the unit in that band: for template-heavy C++
that is most functions with a body beyond trivial accessors. Harm: up to ~2x the middle-end time for those functions
at -O1+. Fix: measure only callees that some retained caller actually calls and that fail the as-built limit there
(lazily, under the mutex that already orders it), and keep the optimized VIR as the function's body. CONFIRMED by
reading; cost not measured (the commits cite run-time gains only).

**VP-P3 (medium) rotate-loops and loop-carried-loads restart the whole function for each loop.**
df77facd36, ca877c8ce4. vir/pass/rotate-loops.cpp:448-464 and loop-carried-loads.cpp:187-203: up to 32 rounds, each
`dominators_build` + `hoist_values_home` (pass/loop-accesses.h:224: `pointers_describe` = a walk of all operands, and a
home[] fill of all values) + a scan of all headers from the last block down (loops rejected in round k are examined
again in k+1) + one Editor/canon. n = instructions, L = rotatable loops: O(min(L, 32) * n) with a constant of ~6 full
walks; a 30k-instruction function with 32 loops is ~200 full walks in these two rows, then `join_blocks_run` and
`hoist-loop-loads-rotated`. unroll-two/unroll-counted show the alternative in the same commit ("every loop at once,
in one edit"). Fix: collect all rotations (innermost first, disjoint loops) and apply in one edit. CONFIRMED.

**VP-P4 (low) pair-loads walks each changed block three times with a 4 KiB table zeroed each time, and may scan the
whole function 64 times.** vir/pass/pair-loads.cpp:57 (`std::array<Piece, 128>` constructed per `block_pairs` call),
:363-374 (find-first, test, rewrite), :163/:179 (`never_written`: all instructions of f per padding question, budget
64 shared by the dry runs and the rewrite, so the rewrite can run out after the dry run said yes; harmless, the load is
then copied). Same triple call in lane-moves.cpp `block_moves` and slot-copies `copy_pieces` (twice per memcpy).
Fix: a per-slot "bytes ever written" mask from one walk. CONFIRMED.

**VP-P5 (low) Linear searches that are fine at today's caps but sit in per-instruction loops.**
loop-bases.cpp:316 (each instruction of each rebuilt block against up to 64 accesses), wide-stores.cpp:147-149 (all
debug values per dropped address), pass-table.cpp `virbuild_pass_counts_find` (linear over units, under a global mutex,
only with -fvir-stats). No action needed unless the caps grow.

Register allocator (55216b88ed, 970957b9e3, 390248d231, ea887ad3e3): read in full. 55216b88ed is a real improvement
(cubic -> word-parallel, capped at 128 MB of bit sets, register-allocation.cpp:3428). The loop changes are O(live-in at
the header) per loop header and O(8) per register choice (`alloc_registers_fixed_around`), `alloc_loop_uses` is O(1):
no new super-linear step. `alloc_register_choose` now applies five "avoid if another is free" masks in a fixed order
(fixed-ahead, fixed-around, hint, loop_homes, next-use): order-dependent heuristics, each justified by one benchmark
(wyhash, blit_trapezoid_row); the 970957b9e3 message records a regression it accepted (wyhash 4-16 bytes 1.25 -> 1.31).
KNOWN from the commit.

### 5. MEMORY

**VP-M1 (medium) Address space and touched pages per thread per pass.** See VP-O1. New reservations of the day
(each per thread, never released): slot-copies 4 (about 1 GiB + 0.5 GiB + 0.4 GiB + blocks), lane-moves 3, merge-stores 3,
overwritten-stores 1, alias 1, condition-merge `read_sides` 256 MiB, allocator `rloop` 512 MiB + `loop_fixed`,
`loop_homes` 256 MiB each. 48 `vreserve` call sites in src/vir now. MAP_NORESERVE keeps this out of RSS until touched,
but every page a pass touches on the largest function a thread ever saw stays resident for the life of a vccd worker,
and x thread count. The memory-footprint goal (reservations and use at most clang's) is not met by construction.
Fix: one scratch arena per thread with mark/release (VP-O1), or `madvise(DONTNEED)` above a high-water mark at
job end. CONFIRMED (reservations); resident growth not measured.

**VP-M2 (low) malloc/calloc in passes.** null-checks.cpp (two callocs per run with a null check), step-compare.cpp
(calloc(insn_count) for every function at -O1+), loop-bases.cpp, wide-stores.cpp:137, inline.cpp:592 and
`sites = malloc(SITE_MAX * sizeof(Site))` per round, allocator's slot sharing (7 allocations per function with spills).
The house goal is minimal allocation; the Context already owns `auxiliary`, `bs[]`, `f->scratch`. CONFIRMED.

**Record sizes.** No field was added to `vir::Insn`, `vir::Block` or `vir::Function` (include/vir/vir.h diff over the
day: new opcodes 110-119, flag bits `VirInsnFlagNarrowByte/Half` on param/ret, `VirBlockFlagShort`,
`VIR_DEBUG_VALUE_LOW32`, operand kinds Vnarrow/Vwide/I16x8, forms Vconst/Vshuffle). slot-promotion's `Field` gained
`overlaps`, `by_lanes`, `into` (8 bytes, per field, transient). `PassContext` gained ~8 fields (stack, per row).

### 6. CORRECTNESS (tripped over, not hunted)

**VP-C1 (low, SUSPECTED) cold-blocks' second rule is dead in the compiler** - see VP-A8.

**VP-C2 (low) null-checks' distance argument allows two pages, its premise one.** vir/pass/null-checks.cpp:34-58:
the accessed address and the compared pointer may each be up to 4095 bytes from the common root, so an access at
`p + 4000` "proves" `p - 4000 != null`; with p = 4000 the access is at 8000, in the second page. The header's premise is
"nothing is mapped at the first and last pages". Harmless on Linux (mmap_min_addr 64 KiB) and the option is off for
the kernel; the comment or the bound (|access - checked| < NULL_PAGE) should agree. CONFIRMED by reading.

**VP-C3 (low) `virbuild_pass_row` returns the row count for an unknown name** (build-attempt.cpp:428-435): the measured
inline cost would then silently be taken after the whole table. No assert. CONFIRMED.

Nothing else found wrong in what was read in full; the memory passes read (slot-copies, pair-loads, merge-stores,
pair-stores, wide-stores, overwritten-stores' new slot rule, memcpy_call_fold, chosen_load_rewrite,
slot-address-loads' outside address, single_stores_find) hold up on volatile, pinned slots, overlap and trap order.

## Known items
- 970957b9e3: accepted regression on short wyhash inputs (commit message). KNOWN.
- e1e00986e7: `keep-todo-lanes-integers` worse than slot-lanes was (commit message). KNOWN.
- 103a6cae0f: "arm64 has not been run" (commit message). KNOWN, see VP-A9.
- AGENTS.md cites `doc/quality/DESIGN-vir-optimizer.md`, which is not in the tree (find doc -name '*vir-optim*': nothing).

## Commit log
Read = the src/vir, src/include/vir, src/codegen/vir side of the diff, or the resulting new file, read in full.
Skimmed = message + parts of the diff or of the resulting file. x86-64 lowering sides not read (other reviewer).

3b93436f70 read (alias/edit/overwritten-stores diff; slot-copies, pair-loads as they are now) - VP-D2 D4 D5 A1 O1 P4
bcfb51b1e4 only skimmed (unroll.cpp structs and message) - VP-D3
c0ee8e4504 skimmed (pair-stores read as it is now; simplify/lanes.cpp not read) - VP-D1
fff36b9b22 read - ok
55216b88ed read - ok (improvement)
ebed273a8e not read (interpreter/virtest)
56f0df31e3 skimmed (opcode coverage checked; vector-constants.cpp header only) - VP-A2 A3 D5
f34b95312e skimmed (opcode coverage; lane-moves header and run function; byte-shuffle.cpp not read) - VP-A2 A3 D5
3a9affe083 skimmed (halves.h read; slot-halves header only) - VP-A1
ce4978d993 read (merge-stores, accessed-bytes.h as they are now) - VP-D1 D2 A2
8d82a8221a skimmed (math-calls rewrite and callee test read; simplify host part not) - ok
d69197d4c7 skimmed (word-division.h, lane-division head, message) - VP-A4 D7
ef7189be59 not read (pass-table rows seen in the current table)
3747fa8a66 skimmed (opcode table and halves.h parts) - VP-A3
a77ed96e45 not read (simplify/lanes.cpp)
fe2c50101c not read
f86bcdd15c not read (slot-lanes, removed by e1e00986e7) - superseded
a7f6a1a59c only skimmed (slot-copies as it is now) - superseded in part by e1e00986e7
a7f9306f86 read through the current slot-copies.cpp - VP-A1
b45c6d337c not read
edd0aa39e2 skimmed (step-compare find/rebuild/run read) - VP-D3 P1 M2
7a981e9818 not read (slot-lanes, removed) - superseded
67f6f6e67c only skimmed (slot-copies Sources as it is now; slot-address-loads part not read)
df77facd36 skimmed (run functions, loop-accesses.h home, natural-loop.h) - VP-P3 D3
efc5b33429 read through the current slot-copies.cpp - VP-A5 (limits fine)
1bea3bd911 read - VP-A2
c4b4d62be7 read through the current slot-copies.cpp - ok
e151a72b20 not read (induction-offsets)
a4d4d24d48 read - VP-A6 P2
af5dfc3d2c skimmed (opcode coverage; wide-products.cpp not read) - VP-A2 A3
e082b8392e read - ok
80b5722226 read (condition-merge part; rules.cpp part skimmed) - ok
d840424358 skimmed (switch-values header and first 140 lines) - VP-D6
313e297cf4 skimmed (loop-bases run function) - VP-P5 M2
5d270a0047 read through the current pair-loads.cpp - VP-P4
1f2f132f13 not read (slot-promotion "stays" per field)
a979b5cd94 skimmed (vector-scalars header and run; pair-stores as it is now) - VP-D1
e1e00986e7 read (slot-promotion diff) - VP-A1 (the precedent for its fix)
52a412af0e not read
edff3c6208 skimmed (cold-blocks read in full; condition-merge/rules parts not) - VP-A8 C1
9bc3427903 read - ok
26821a9c77 skimmed (integer-division.h head, message) - VP-D7
270aa9fc92 skimmed (flags, demanded-bytes tail) - ok
8c7613e411 read - ok
84ce938f5b read - VP-A9
f8990e3c9e not read
380ce075ff read - VP-A7 M2
02ffa7fc5f only skimmed (opcode table) - VP-A3
d2931d9d58 only skimmed (hoist-loop-values run function, loop-motion.h) - VP-D3
d4fc00814b only skimmed (opcode table) - VP-A10
ca877c8ce4 skimmed (loop-rounds.h head, run functions, message) - VP-D3 P3
ea887ad3e3 read - VP-A5
a240d1c5ee skimmed (alias.cpp pointers_describe/pointers_distinct as they are now) - VP-D4
970957b9e3 read - VP-M1, ok otherwise
232447d28b read - ok
290b8f8e07 read - VP-A6 P2
0ef9192e82 not read
de54e7f3c2 not read (block-order)
5bae2613a4 not read
5fbb1f0bc9 not read (vectorize) - VP-A10 by size only
193368a2cf read - ok
d1a4dfbdff read - ok (VP-D4)
390248d231 read - ok
84bab3df5d read (null-checks.cpp in full) - VP-C2 M2
f90750f28e not read
749f4de1e7 not read (2 lines)
31b16760e9 read (wide-stores as it is now) - VP-D1 A2 A5
778a43ecf1 read (wide-stores as it is now; interpreter part not) - VP-P5
5e97dd39c1 only skimmed (message, unroll structs) - VP-D3
103a6cae0f only skimmed (message) - VP-A9
72d816ea2d read - ok

Coverage: 28 read, 26 skimmed, 17 not read (of 71).
