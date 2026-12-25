# VIR loop, store and control-flow passes; the builder's calls and copies — review notes

Commit 0482f43e06, read only (no build, no test, no probe).  Paths are relative to `src/` unless they
start with `doc/`.  Tags: `[high|medium|low]`, then `[CONFIRMED]` (the code as read does it), `[SUSPECTED]`
(with what would settle it) or `[KNOWN]` (in `TODO.md`'s R24 list or in `06-vir.md`; one line).
Not repeated here: the findings of `06-vir.md` and `11-vir-passes-builder.md`.

## Coverage

Read in full (some through `grep -v` of blank lines and one-line comments, every code line seen):

- loops: `vir/pass/natural-loop.h`, `loop-rounds.h`, `loop-motion.h`, `loop-accesses.h`, `unroll.cpp`
  (1290), `unroll-branches.cpp` (1169), `unroll-counted.cpp` (372), `delete-loops.cpp` (533),
  `rotate-loops.cpp` (470), `induction-offsets.cpp` (760), `pointer-inductions.cpp` (282),
  `count-down.cpp` (377), `step-compare.cpp` (223), `loop-pairs.cpp` (664), `loop-bases.cpp` (332),
  `hoist-loop-values.cpp` (341), `hoist-loop-addresses.cpp` (335);
- stores and memory: `accessed-bytes.h`, `halves.h` (164), `slot-forwarding.cpp` (528), `slot-copies.cpp`
  (590), `slot-address-loads.cpp` (860), `dead-stores.cpp` (183), `overwritten-stores.cpp` (222),
  `merge-stores.cpp`, `wide-stores.cpp`, `pair-stores.cpp`, `pair-loads.cpp`, `aggregate-copy.cpp` (1065),
  `lane-moves.cpp` (814), `load-sink.cpp` (340), `address-sink.cpp` (311), `increment-sink.cpp` (252);
- control flow: `block-copy.h` (72), `condition-merge.cpp` (737), `thread-branches.cpp` (589),
  `switch-values.cpp` (494), `join-blocks.cpp` (284), `cold-blocks.cpp` (95), `constant-division.cpp`
  (248);
- builder: `codegen/vir/lower-memory.cpp` 650-1210.

Read in part:

- `vir/pass/address-clone.cpp` (497): the counting, the candidates and the split (to about line 440); not
  the last loop that emits the clones.
- `vir/pass/block-order.cpp` (277): `blocks_reorder`, the loop grouping, the start of the depth-first
  walk (to about 230).
- `vir/pass/vectorize.cpp` (4546): the function index from 1600 on, and lines 2810-3033 (`exit_test_read`,
  `preheader_build`, `vector_count_make`).  Not read: the lane builders (1627-2350), the body, the latch,
  the join and the reductions' epilogue (3034-3700), `byte_or_reduce`, `staging_commit`.  Priority 4 is
  therefore mostly open.
- `codegen/vir/lower-call.cpp` (2167): the function index; 935-975, 1264-1480 (`virbuild_call`: signature,
  argument words), 1596-1630 (result), 1874-1926 (parameters' homes), 1967-2030 (`virbuild_ret`).  Not
  read: `virbuild_classify` (117-545), the vector and bool-vector results, `virbuild_params`' record paths.
- `codegen/vir/lower-value.cpp` (3694): 340-470 (binary operators), 640-760 (switch).  The rest not read.
- `codegen/vir/exceptions.cpp` (371): to about line 330.
- `vir/alias.cpp`: 9-231 again for `slot_address`, `slot_access`, `slots_escaping`,
  `slot_may_be_written`; `vir/verify.cpp` 595-625; `doc/SPEC-vir.md` only by `rg` for opcode rows.

Not opened: `codegen/vir/lower-control.cpp`, `codegen/vir/lowering-driver.cpp`,
`codegen/vir/pass-table.cpp` (so nothing below is about the order of the rows), `trivial-parameters.cpp`,
`block-snapshot.h`, `vir/integer-division.h`, `vir/byte-shuffle.h`, the walker (`codegen/walk/`).  What
the walker does before it calls the builder (argument extension, evaluation order, bit-field
read-modify-write: `virbuild_load`/`virbuild_store` refuse a bit-field lvalue, `lower-memory.cpp:425,514`)
is not reviewed here.

## State

The passes are careful.  Of some forty files read in full I found one confirmed bug in a pass that can
leave a function inconsistent (rotate-loops, only at the block limit), two confirmed low ones in
lane-moves, and no miscompile in a common path.  The arithmetic that usually goes wrong (trip counts in
narrow types, wrap, `!=` loops, inclusive bounds, zero-trip entry, exit values) is written out case by
case and holds for every case I followed.  The cost of that care is breadth: every pass takes one exact
shape, with its own recognition of counters, constants and private slots, so the neighbouring shape is
simply not optimized and the same analysis exists five to seven times.  The store passes are all
block-local with a private table each; nothing looks across a join.

The builder part read has the one finding of substance: a fixed array of 8 written with up to 16
entries (`lower-memory.cpp:977`), and volatile aggregate copies that lose `VOL` (`:1004`).

## Passes: shape accepted, shapes rejected

Limits are the constants in the files.  "Rejected" lists what a reader would expect next to the shape.

| pass | shape accepted | neighbouring shapes rejected |
|---|---|---|
| unroll (`unroll`, `unroll-converted`) | top-tested or do-while loop of straight-line blocks, constant counter simulated for <= 16 trips (wrap and narrow width simulated exactly); or two "moving" values of one root compared by eq/ne; side exits to single-predecessor blocks without parameters, values through new parameters (<= 16) | a value read where a side exit and the normal exit join (`break` then a use of `i`); calls; > 32 blocks, > 640 instructions; > 8 scalar trips under the vectorizer unless a small slot; ordered i32 compares of the two-value form; `unroll_find` gives up after the first latch-index mismatch instead of trying the other side |
| unroll-branches | natural loop with branches and calls, counter parameter with constant start, every latch `add p, step`, bounding test dominating all latches, <= 8 trips, <= 480 instructions, <= 4 loops a function; pointer form (eq/ne against start + constant); values read outside go through new slots (4/8 bytes, <= 16); one peeled round (x86 heuristics) | a narrow counter whose test reads the same `ext` as the latch; vector values read outside; i32 steps written as `add p, -1` [KNOWN 06: `integer_constant`] |
| unroll-counted | header + one body block (`LoopRounds`: <= 40 instructions, <= 16 parameters), `p cond n`, n from outside, constant step with abs(c) <= 4096, 2/4/8 rounds within 28 instructions; slt/sle/ult/ule/sgt/sge/ugt/uge, `!=` by unsigned distance, pointer `ult` | the compare written with the counter on the right (`n > p`); bodies of several blocks; loops marked short or cold; known trips < 2U |
| delete-loops | one back edge, <= 64 blocks, no inner cycle, no effect, one exit block; ends by the latch's `Finite` flag or by `ends()`; a final value only for counter step +1/-1 with ne/slt/ult (ne/sgt/ugt), exit from the header alone: entry + rounds * addend, addend any invariant | counter steps other than 1; exits from the body; `add p, -1` on i32 [KNOWN 06]; superlinear search [KNOWN R24-10] |
| rotate-loops | header <= 10 instructions, no write, call or volatile; body with one predecessor; readers of header values dominated by the body or by an exit the header owns (<= 16 values); <= 32 loops | headers with a store; values read at a join behind both exits |
| induction-offsets | one preheader, one latch, counter `add i, c` with 1 <= c <= 2^20; i32 needs a bound (header compare against a constant, no wrap) or nsw / step 1 behind `i < N`; scales `mul`/`shl` by a constant < 2^31, <= 4 of them; the counter dropped when only the compare is left | down-counting loops (`add i, -c`, `sub`); a variable step; two latches |
| pointer-inductions | a counter starting at 0, step 1 (i32: nsw); pointer parameters `ptradd p, K` become `P0 + sext(i) * K` at each reader | any other counter (start != 0, step != 1); done whenever such a counter exists, no cost test (induction-offsets after it is relied on) |
| count-down | counter read only by its own add; the add read by the latch `br`, one compare (one use) and its `brif`; test block dominates the latch, two predecessors; step +1/-1 with `!=`, or ordered with `first < bound` known from constants or <= 8 dominating branches | a counter with any other reader (an index); steps that do not divide the span |
| step-compare | within a block a compare of the counter against a constant (or a `brif` on the counter) moved behind `add/sub counter, const`; eq/ne modular, signed order with nsw; window 8 | unsigned order; i32 `add x, -1` [KNOWN 06] |
| loop-pairs | two f32 header parameters as lanes of `f32x4`; one latch block; fadd/fsub/fmul/fmin/fmax/fneg/fabs/select(fcmp), adjacent loads, halves of an i64; lanes extracted in the one exit block | any other read inside the loop; f64 pairs; fenv functions; `-mstrict-align` |
| loop-bases | `ptradd b, [mul/shl k] (ext.4s? (add/sub nsw i, x))`, x from outside: base in the preheader; <= 4 bases | narrow sums without nsw; unsigned (zero-extended) index sums |
| hoist-loop-values | instructions whose effects are exactly P (F and Uf ignored); UB flags dropped unless the block runs every round; a register-pressure count per target | loads, divisions (U), calls to pure functions |
| hoist-loop-addresses | innermost loops with a top `brif` and two predecessors; `ptradd base, index` over i64 ext/mul/shl/add chains from outside, <= 4; reassociates `(p + x) + y` | loops tested at the bottom; outer loops |
| slot-forwarding | forward sweep; a table inherited from a single predecessor numbered lower; a load of exactly the bytes of one store (same slot, offset, size), conversions between i32/i64/f32/f64/ptr; zero fills <= 64 bytes | a load of part of a store or of two stores (pair-loads does some, in one block); anything across a join; an entry of an escaped slot dies at any write, call or barrier |
| slot-copies | `memcpy` of constant length between a slot and anything (the source may be a select or parameter of slots, depth 4): 1/2/4/8 bytes, <= 4 vectors of the slot's vector access type, or <= 64 bytes field by field (<= 16 fields, <= 8 if all narrow) | pinned slots; lengths that are not a field cover; no look at `-mstrict-align` |
| slot-address-loads | a load (<= 16 bytes) through a select or block parameter (depth 6, <= 8 leaves) of slot addresses plus constant offsets; an outside address among them when it is certainly loaded or was read before, and the slots are exposed nowhere | stores through such pointers; trees with a non-constant offset; one parameter rewrite a block a round |
| dead-stores | flow-insensitive: a store or zero fill of a private, unpinned slot outside the byte span [lowest, highest) of all loads of the slot; a memcpy into a slot nothing else names; an unread `p2i` | a store overwritten before the next read (overwritten-stores, in one block only); per-byte liveness (a hole between two read fields counts as read) |
| overwritten-stores | in a block, <= 32 pending: a later store to the same address value of at least the width, or a slot byte cover | across blocks; a store covered by two later ones |
| merge-stores, merge-slot-stores | in a block, <= 64 pending stores of <= 8 bytes: adjacent constants (2/4/8, 16 on x86-64 as `vconst`), or one value repeated (`and`/`mul` replication, `vsplat`); 8/16-byte copies into or out of a whole private slot as load + store | values that differ (pair-stores takes two f64); stores in different blocks; a run broken by any instruction that is not pure |
| wide-stores | x86-64 with AVX, in a loop block: two stores of one 16-byte vector made in front of the loop, 16 bytes apart: `vjoin` + one 32-byte store | two different vectors; arm64; strict-align |
| pair-stores | in a block: lanes 0 and 1 of one 16-byte vector stored 8 bytes apart; x86-64: any two computed f64 | integer pairs (arm64 has `stp`); loaded values; constants |
| pair-loads | in a block, private slot: a load of f32/i32/f64/i64 or a 16/32/64-byte vector covered by one wider or by two halves' stores; an integer of 2/4/8 bytes from <= 4-byte stores with never-written padding as 0; a 16-byte vector whose upper half nothing writes | stores in a predecessor; loads of 1 byte; sign-extending 4-byte loads into i64 |
| aggregate-copy | along a straight line of blocks: memcpy onto itself; `memcpy D, $S` with $S only filled before (all uses on the line) retargeted to D (a private slot, the result object, a pointer parameter); `call sret $S; memcpy D, $S`; a record zeroed + <= 4 field stores copied or read as a word; then every memcpy <= 16 (x86-64) or 32 bytes with a slot side split into 8/4/2/1-byte moves | all rules need the memcpy's flags to be 0; $S read before it is fully written; sources at an offset; any use of $S off the line |
| lane-moves | x86-64, in a block: per value and per byte of a private slot's first 64 bytes, which byte of which 16-byte vector (or zero, or memory behind a pointer); a gathered vector becomes one `vshuffle`, one load + shuffle, one `vinsert`, or two `unpcklps` + `movlhps` | 32/64-byte vectors; bytes beyond 64; more than two source vectors; blocks of > 8192 instructions lose the tail |
| load-sink | x86-64, in a block: a load with one reader (target instruction, float or vector arithmetic, integer arithmetic of the load's width, compare) moved in front of it with its address chain; passes <= 32 stores it provably misses | readers in another block; any call, memcpy or atomic between |
| address-sink | -O0/-O1 x86-64, in a block: `i2p`, i64 add, mul/shl by a constant whose uses are all addresses: recomputed in front of each access, chains <= 6 | parts with a use outside the block |
| address-clone | x86-64: `ptradd b, const` with >= 2 uses cloned in front of each load/store; `ext.4s(add/sub nsw x, c)` indexes split into the indexed part and a displacement | slot addresses; byte loads (the lowering wants them on one address); sums without nsw |
| increment-sink | in a block (<= 65520 instructions): add/sub/ptradd of a constant moved behind the last use of its base when nothing reads the sum earlier | a base used by the terminator; across blocks |
| condition-merge | `brif` on a constant or slot address folded; a block that only tests its parameter (p, p ==/!= K, p ^ K, low bytes) bypassed by a predecessor (or a relay's predecessor, <= 32) passing a constant; `b: brif c1, S, O` + `S: c2 = icmp; brif c2` joined as and/or when O's arguments agree and (default) if-conversion can follow | S with anything but one compare; compares against 0 or -1 (kept as cbz/tbz); c1 not a chain of compares |
| thread-branches | a block m (<= 8 instructions, <= 16 parameters, no call, not a loop header, <= 32 ways in) ending in `brif c` where some way in knows c from a dominating `brif` on the same value (or its compare with 0); all agree: the test goes; else one copy of m | knowledge from a different compare of the same operands (`a < b` then `a >= b`); switches; values of m read where its sides meet in more than one block |
| switch-values | every case reaches one join (or returns) through an empty block; each argument Same, Prefix, Linear, Packed (<= 64 bits) or Bit; <= 8 arguments, <= 3 computed, <= 64 runs | case sets that straddle 0 of a signed selector (see BUGS 10); tables in memory |
| join-blocks | a block ending in `br` takes in a successor with one edge in, no parameters, not a landing pad | functions with a `labeladdr` |
| cold-blocks | blocks from which every path traps, landing pads, and what only they reach, marked cold | nothing by profile or by `__builtin_expect`; at most 4 rounds of propagation |
| constant-division | sdiv/udiv/srem/urem of i32/i64 by a constant != 0: shift, multiply-high, exact division by inverse | remainder by a power of two is still quotient, multiply, subtract (3 instructions) unless the simplifier got it first |

## Corrections to 11's OPTIMIZATION GAPS (claims made there from header comments)

- LICM "pure values only": confirmed in the code.  Precisely: effects == P after masking F and Uf, so a
  division (U) and every load stay; UB flags are dropped on the moved copy unless its block runs every
  round (`hoist-loop-values.cpp`).  Loads have their own pass (`hoist-loop-loads`, 11's scope).
- Rotation limits (10 instructions, 32 loops): confirmed; 11 did not list that every reader of a header
  value must be dominated by the body or by an exit the header owns, which is what refuses most loops
  whose counter is read after the loop.
- "One counter with a constant step" for the induction passes is too generous: induction-offsets is
  up-counting only (step 1..2^20), pointer-inductions needs start 0 and step 1, count-down needs a
  counter nothing but the test reads.  A `for (i = n; i > 0; i--) a[i]` loop gets none of the three.
- delete-loops' exit values ("the `s += 3` case"): the addend may be any invariant, but the counter must
  step by +1 or -1 and the only exit must be the header's.
- unroll-counted "one-block loops of at most 14 instructions": the budget is 28 / U (14 at U = 2, 7 at
  U = 4, 3 at U = 8) over header + one body block; `!=` and pointer forms are taken too.
- Full unrolling: 16 trips / 640 instructions (8 scalar trips while the vectorizer may still want the
  loop); unroll-branches 8 trips / 480 instructions / 4 loops, plus one peeled round.
- Dead store elimination: dead-stores is a span test, not per byte and not flow-sensitive;
  overwritten-stores also covers escaped slots by byte cover but only inside one block.
- Store-to-load forwarding: exact ranges only, zero fills <= 64 bytes, no join, single lower-numbered
  predecessor.

## DUPLICATION

- The pending-store window is written three times with the same skeleton (not pure or `x86` flushes,
  volatile flushes, `accessed_bytes`, `may_overlap`, a mark per instruction, rebuild): `merge-stores.cpp`
  `Merger::block`, `wide-stores.cpp` `block_pairs`, `pair-stores.cpp` `block_pairs` (and, by its call of
  the same helper, `float-pairs.cpp`).  `GONE`/`JOINED + earlier` is the same protocol in two of them.
- "What does this private slot hold here" exists in five forms with different granularity:
  slot-forwarding (exact ranges), pair-loads `Pieces` (ranges, halves), lane-moves `SlotBytes` (per byte),
  aggregate-copy `RecordInit` (zero + 4 fields), overwritten-stores (pending covers).  One block-local
  byte map with "value v, byte k" entries would serve all five; each new one re-derives which
  instructions invalidate.
- A memcpy becomes loads and stores in four places with four size rules: the builder's `virbuild_copy`
  (1/2/4/8, 16 with a slot side, vectors), slot-copies `copy_replace` (fields, <= 64), aggregate-copy
  `copy_split` (<= 16 / 32), merge-stores `copied_whole` (8/16 of a whole private slot).
- `pair-stores.cpp` `lane_of` is `halves.h` `HalfBuilder::vector_of` without the editor.
- Constant readers, each with its own reading of an i32: `alias::integer_constant` (zero-extends;
  KNOWN 06), `condition_merge::integer_constant`, `switch-values` `constant_of`, `address-clone`
  `address_constant` (all three sign-extend), and from the loop passes `ind_constant`, `ptr_constant`,
  `hoist_constant`, `round_constant`, `integer_of`, `signed_constant`.
- Block lookup by binary search over `first` in unroll, unroll-branches, induction-offsets,
  hoist-loop-addresses, loop-bases; dominance helpers `ind_dominates`, `ptr_dominates`,
  `LoopFinder::dominates`; "behind a side" as `is_behind` in both thread-branches and condition-merge.
- The list of copyable instructions: `unroll.cpp`, `unroll-branches.cpp`, `loop-rounds.h`
  `round_copyable`, rotate's `header_is_copyable`, thread-branches' `block_is_copyable`.
- The reader rewrite in `unroll-branches.cpp` is verbatim twice (695-736 in `loop_unroll`, 926-967 in
  `loop_peel`).
- Per-value use counts packed into `f->scratch` with a private bit layout in address-sink (12 bits),
  address-clone (22 bits), increment-sink (16-bit positions), load-sink (reader + user arrays).
- The thread-local `reserve<T>` helper in slot-address-loads and aggregate-copy (and, by `rg`, others).
- Jump threading is done by three passes on three criteria: condition-merge `fold_and_thread` (a
  constant passed to a tested parameter), thread-branches (the same condition), unroll-branches
  `loop_entry_fold_run` (a loop's entry test).

## ARCHITECTURE

- No memory analysis is shared.  Every store or load pass walks one block with its own table, so
  nothing is known across a join or a loop, and each pass repeats the invalidation rules (which
  instruction may write, what an escaped slot is, what volatile does).  The escape test is shared
  (`alias::slots_escaping`) and that is why these passes are sound: a slot address under a `ptradd`
  counts as escaped, so "private" means "only named directly".
- In-place edits beside the editing layer.  thread-branches (`branch_decide`, `copy_make`, argument
  lists), slot-address-loads' sweep (br lists), aggregate-copy (instructions rewritten where they are,
  an attachment list of its own), count-down, rotate-loops and join-blocks' in-place path all write
  `f->insns` or `f->extra` directly and then call the editor or canon.  A failure in between has no
  undo; BUGS 3 is one instance.  The editor has no call for "this terminator gets this target or this
  argument list", which is what most of these edits are.
- Target decisions inside shared passes: `f->target == X8664linux` in merge-stores, wide-stores,
  pair-stores, address-clone, lane-moves, aggregate-copy's split size; register counts {11, 12} and
  {24, 26} in hoist-loop-values.  They do not interpret target instructions, so the rule in `AGENTS.md`
  holds by the letter, but the costs belong in `PassContext`.
- `-mstrict-align` is each pass's own business: merge-stores, pair-stores, wide-stores, loop-pairs and
  the vectorizer read `ctx->aligned_accesses`; slot-copies, aggregate-copy's split and pair-loads do not
  (BUGS 7).
- A volatile aggregate has no representation: `memcpy` has no `VOL` bit (`vir.h:1120`), so the builder
  must turn such a copy into volatile word accesses, and does so for 16 bytes only (BUGS 2).
- Loop passes rewrite one loop per analysis round (cfg, dominators, canon each time); the round limits
  (32 rotations, 32 induction edits, 16 pointer edits, 64 threading rounds) are what bounds them, and a
  function with more loops than the limit is silently left half done.

## PERF

- [medium][CONFIRMED] `thread-branches.cpp:227` `readers_find` walks every block and every operand of
  the function for each candidate m, and a candidate that fails there is not counted against
  `THREAD_TOGETHER_MAX`, so a function with n partly decided `brif` blocks costs n * size per round, up
  to 64 rounds (each also rebuilding cfg and dominators).  Fix: scan only the blocks m dominates (the
  dominator tree's preorder range), and stop a round after a fixed number of failed candidates.
- [medium][CONFIRMED] `aggregate-copy.cpp:535,681` `line_each` restarts at the first block of the straight
  line for every `memcpy` whose source is a slot: a long initializer block with n record temporaries is
  n * block length.  Fix: note per slot the first use on the line during the scan.
- [low][CONFIRMED] `loop-pairs.cpp:92-101` `in_loop` is linear over the blocks per query; the pass also
  `calloc`s its use and membership arrays per round, up to 16 rounds.
- [low][CONFIRMED] `induction-offsets.cpp` `ind_uses_classify` clears `f->scratch` over all instructions
  and scans all dominated blocks per candidate header parameter.
- [low][CONFIRMED] `unroll-branches.cpp` `copy_debug_values` scans all debug values per copied
  instruction; `block_reaches` `calloc`s per candidate in `loop_entry_fold_run`; `unroll.cpp`
  `unroll_records_clear` scans all debug values per block.
- [low][CONFIRMED] `lane-moves.cpp` runs `block_moves` over every block of any function that has one
  16-byte vector value, copying a 256-byte `Origins` per instruction, and up to three times for a block
  that changes.  A per-block test "has a vector load of a slot or a `vinsert`" would skip most.
- [low][CONFIRMED] `slot-address-loads.cpp:840` clears `select_round` over all instructions each round
  (<= 8 rounds), and `pair-loads.cpp` `never_written` scans the function per padding hole (capped at 64).
- [KNOWN] `motion_apply` scanning all values per preheader (06); delete-loops' search (R24-10).

## BUGS

1. [medium][CONFIRMED] `codegen/vir/lower-memory.cpp:977` — `std::array<uint32_t, 8> part` is filled
   with `count = n / chunk` entries (`:978-990`), and the branch is entered for `64 < n <= 512`,
   `n % 32 == 0` (`:957-965`).  With AVX2 but no AVX-512BW the chunk is 32, so a vector type of 288 to
   512 bytes gives 9 to 16 loads into an array of 8: a write past it on the compiler's stack (the store
   loop reads the same slots back).  With AVX-512BW the chunk is 64 and count <= 8.  Smallest fix:
   `std::array<uint32_t, 16>`, or let the branch require `n <= 8 * chunk`.  Reaching it needs
   `vector_size(288..512)` copied under `-mavx2`; I did not run it.
2. [medium][SUSPECTED] `codegen/vir/lower-memory.cpp:1004-1017` — a copy of 1, 2, 4 or 8 bytes is a plain
   load and store; `e->volatile_untag_depth` is honoured only by the 16-byte path (`:1027`) and by
   scalar accesses (`:474`, `:569`).  Longer copies are a `memcpy`, which cannot be volatile at all.
   If the walker reaches `virbuild_copy` for a volatile record (the 16-byte path says it does), the
   accesses of an 8-byte volatile struct are ordinary ones that slot-forwarding, merge-stores and
   dead-stores may merge or drop.  Settle: `struct S { int a; }; extern volatile struct S v;
   int f(void) { struct S t = v; struct S u = v; return t.a + u.a; }` at `-O2` with
   `-fvir-dump-after` of the builder's last row: two loads flagged volatile are expected.  Fix:
   `fl |= VirInsnFlagVol` in that branch as at 1027; for longer ones split into volatile words or refuse.
3. [low][CONFIRMED] `vir/pass/rotate-loops.cpp:349-371` — `rotate()` rewrites the latch's `br` in place
   (`jump.c = 0`, new target) before the loop that adds the four blocks and can `return false` when the
   block limit is reached; the header then keeps its parameters while the latch passes none.  Fix: add
   the blocks first, edit after.
4. [low][CONFIRMED] `vir/pass/lane-moves.cpp:473` — `gathers()` reads `f->insns[low.a].type` whatever
   `low` is.  For a `vconst` `a` is a place in `extra`, for a parameter a group number, for a load an
   address: the heuristic then reads an unrelated instruction, or one past `insn_count` left from an
   earlier function, and the decision to rewrite can differ from run to run.  No wrong code, but output
   that is not a function of the input.  Fix: read it only when `low.op` is `vinsert` or `vsplat`.
5. [low][CONFIRMED] `vir/pass/lane-moves.cpp:513-535` — `Insertion::read` accepts a lane in which some
   bytes are the vector's own (identity) and the others the scalar's, and then inserts the whole scalar.
   It needs a store of the scalar over a lane followed by a narrower write that restores part of the
   lane from the same vector (a 2-byte `memcpy` between two slots holding that vector), so it is far
   from common code.  Fix: require `size` scalar bytes.
6. [low][SUSPECTED] `vir/pass/merge-stores.cpp:373-377` — two 8-byte stores of one value from in front
   of a loop become `vsplat` to `i64x2`; the value's type is not looked at beyond f64, so a pointer is
   splatted as it is.  SPEC's row says the operand is the lane type.  Settle: `struct P { void *a, *b; };
   void f(struct P *s, int n, void *p) { for (int i = 0; i < n; i++) s[i].a = s[i].b = p; }` on x86-64
   at `-O2 -fvir-verify`.  Fix: `p2i` first.
7. [low][SUSPECTED] `vir/pass/aggregate-copy.cpp:923-948` and `slot-copies.cpp:497-520` — the pieces of
   a split copy are 8-byte loads and stores that claim the memcpy's alignment (1 when the builder gave
   none) and `ctx->aligned_accesses` is not read, where merge-stores and pair-stores refuse exactly
   this.  Whether it is wrong or only slow depends on what arm64's lowering makes of an 8-byte access
   of alignment 1 under `-mstrict-align` (`arch/a64/vir/memory.cpp:29` passes the alignment on; not
   read further).  Settle: `struct S { char c[16]; }; void g(struct S *); void f(struct S *d)
   { struct S t; g(&t); *d = t; }` for arm64 with `-mstrict-align -O2 -S`: no `str x` to `d`.
8. [low][SUSPECTED] `codegen/vir/lower-value.cpp:684` — the case array is `malloc`ed, then
   `virbuild_label_block` and `virbuild_extra_append` run before `free`; if either fails the build
   through `virbuild_fail` (which does not return: line 687 uses it so) the array leaks once per failed
   function.  Settle by reading `virbuild_extra_append`'s limit path.  Fix: fill a region or the
   builder's own scratch.
9. [low][SUSPECTED] `codegen/vir/lower-value.cpp:409-413` — every signed add, sub and mul gets `nsw`
   whatever `size` is.  That is right for 4 and 8; if the walker ever asks for a signed operation at
   size 1 or 2 (a compound assignment done at the narrow width), the i32 operation would claim no
   overflow where C converts back with wrap.  Settle by reading the walker's callers of `virbuild_bin`
   for the sizes they pass (not done here).
10. [low][CONFIRMED] `vir/pass/switch-values.cpp` `runs_find` — cases are unsigned and sorted
   (SPEC C5), so `case -1: case 0: case 1:` on an int is {0, 1, 0xffffffff}: the span is 2^32 - 1 and
   none of Linear, Packed, Bit applies.  A missed optimization, not wrong code.  Fix: start the index
   at the case after the largest gap (a rotation), as the builder's own range split already knows.
11. [low][CONFIRMED] `vir/pass/unroll.cpp` `unroll_find` returns false after the first latch-index
   mismatch instead of trying the other side; a missed shape only.
12. [low][CONFIRMED] `vir/pass/hoist-loop-addresses.cpp` — `apply()`'s result is ignored and the pass
   reports a change regardless; `vir/pass/unroll-branches.cpp` `pointer_trips` leaves `next_tested`
   from the integer attempt (unused by the copier, so harmless today).
13. [KNOWN] i32 negative constants read as large positive ones by `alias::integer_constant` make
   unroll-branches, delete-loops, step-compare and induction-offsets miss `add x, -1` (06); R24-10
   (delete-loops superlinear); R24-3 (> 64 header parameters).

## Checked and sound

- Trip counts.  `unroll_trips` simulates the counter in its own width, so wrap and narrow counters are
  exact.  unroll-counted's guards (`fits`, the limit arithmetic) hold for slt/sle/ult/ule and the
  mirrored four, for `!=` by unsigned distance and for pointers.  The vectorizer's `exit_test_read` and
  `preheader_build` (2810-3033): i32 counters are extended by their signedness before the span is taken,
  64-bit signed spans are guarded by the loop's own test, unsigned ones by `ule`, `!=` needs a
  power-of-two step and a span that is its multiple, and a negative span always falls to the scalar loop.
  (`d + ac - 1` can wrap only for spans above 2^63 - 2^20.)
- Zero-trip entry after rotation: the front copy is the whole test.  delete-loops' final value: entry +
  rounds * addend with the i32 round count zero-extended is right for both directions.
- induction-offsets: every compare rewrite is exact under the bound or nsw it requires.  (`ind_bounded`
  with `uge 0` lets `most` wrap, harmless: that edge is never taken.)
- hoisting: nothing that can trap moves; UB flags are dropped; loop-bases and hoist-loop-addresses move
  address arithmetic only and drop nsw/nuw.
- Batching several loops into one edit (unroll) is sound: `Editor::finish` renames every operand of
  every block.  Operand lists exist only on call, ret, invoke, br, asm, asmgoto (`vir.cpp:467-512`), and
  the copiers copy those lists; `BlockCopy::renamed` would write a shared list in place, but
  thread-branches refuses blocks with effect C, which is all of them.
- Private slots: `slots_escaping` marks a slot whose address is under a `ptradd`, a non-zero or
  variable `memset`, a variable-length `memcpy`, or any non-address operand, so the block-local tables
  of slot-forwarding, pair-loads, lane-moves, merge-stores and overwritten-stores cannot miss a write
  through a computed address.  Calls cannot write a private slot; `setjmp` clears slot-forwarding.
- Volatile loads and stores are left alone by every store pass read (each tests `VirInsnFlagVol`, and
  flushes its window).  Partial overlap: forwarding is exact-range only; pair-loads' pieces are disjoint
  by construction (`written` removes overlaps before `add`); a forgotten piece can only lose a rewrite
  because padding is re-checked against the whole function.
- Little-endian byte order is assumed throughout merge-stores, pair-loads, halves.h, lane-moves; both
  targets are.
- slot-address-loads: a rewritten load moves to its predecessors' ends, and nothing between there and
  the old place writes the leaves (`unwritten` on the single-predecessor chain); an outside address is
  loaded early only when certainly loaded later or already read, with nothing that may write or not
  return between; alias tags are dropped on speculative arms.
- aggregate-copy: the use counts can only be too high after its own edits (a made instruction that names
  $S refuses the retarget), a `returns_twice` call marks every slot escaped, a retargeted load must read
  bytes stored earlier on the same line, the result object is used only when its address goes nowhere,
  alignment claims are lowered to what D has, alias tags are cleared.
- condition-merge: all four and/or/flip cases of the join are right; the second compare is pure and its
  operands dominate b; O's arguments must be the same values on both edges; threading past M requires
  that no parameter of M is read on the side taken, and a shared loop header is refused.
- thread-branches: knowledge taken from a dominating single-predecessor edge holds inside loops too (a
  new instance of c must pass that edge again); in-place decisions within a round only remove edges, so
  stale dominance stays valid; copies in one round are pairwise apart.
- constant-division: powers of two, `INT_MIN` divisors, negative divisors (quotient negated, remainder
  from the positive divisor), divisors >= 2^(bits-1), exact division by the odd inverse, i32 through a
  64-bit product.  (`vir/integer-division.h`, the magic numbers themselves, not read.)
- load-sink, address-sink, increment-sink, address-clone move or duplicate pure instructions only; a
  sunk load passes only stores proven apart (private slot, or same base and disjoint bytes), <= 32.
  `ptradd` flags must be 0 (SPEC), so splitting an address loses no claim; `ext` may take a wider
  operand and a shift count either integer type (SPEC rows 31, 20, 21), which several passes rely on.
- join-blocks, cold-blocks, block-order change no value; switch-values' index is `v - low` compared
  unsigned against the span, default kept.
- Builder: narrow integer parameters are extended by the callee itself (`lower-call.cpp:1897-1900`),
  narrow results by the callee before `ret` and again by the caller (`:1619-1625`, `:2012-2017`), so
  nothing trusts the other side's upper bits; the caller's extension of narrow arguments is the
  walker's and was not read.  A 16-byte copy with a slot side reads both words before writing either.
  The switch's ranges are masked to the selector's width, split across the sign, and sorted unsigned.
  Landing pads: the selector compare is against `ehtypeid`, a filter is any negative selector, a scope
  with `catch (...)` ends the chain, cleanups that throw go to a terminate pad.

## Unsure

- Whether `virbuild_copy` is ever entered with `volatile_untag_depth` set for sizes other than 16
  (BUGS 2 rests on it).
- Whether a record argument's last piece of 3, 5, 6 or 7 bytes, loaded as a whole word
  (`lower-call.cpp:1425-1470`: `bytes` other than 1, 2, 4 takes `virbuild_call_word_load`), always has
  8 bytes of slot behind it; that is the walker's slot size.
- aggregate-copy's rules all require `!in.flags` on the memcpy.  The builder emits flags 0
  (`lower-memory.cpp:1039`); if some pass in front of it sets the alignment bits, the rules stop
  applying without a word.  Not checked which pass writes those bits.
- The pipeline order (which of these passes sees which other's output) was not read at all.
