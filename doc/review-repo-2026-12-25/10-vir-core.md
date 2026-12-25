# VIR's core (allocator, checker, verifier, interpreter, analyses, text form) — review notes

Commit 0482f43e06, read only: nothing was built or run.  Paths are relative to `src/` unless they start
with `doc/`.  This continues `06-vir.md`, whose Coverage section lists these files as not read; its
findings are not repeated (a `[KNOWN]` line names the one a note extends).

## Coverage

Read in full by the reviewer: `vir/register-allocation.cpp` (4186, every line),
`include/vir/register-allocation.h` (266), `vir/register-allocation-check.cpp` (827),
`vir/slot-colouring.cpp` (373), `doc/SPEC-vir.md` section 15 (1142-1478).

Read in full by two assisting readers (same method, their notes merged here; I checked seven of their
claims against the code myself: the two `vir::verify(..., nullptr, ...)` call sites, `verify_asm_check`'s
unit guard, T1's early return, the three `is_stopped` sites, the interpreter's `f2s` exception,
`FunctionBuilder::convert`, the one writer of `VirInsnFlagLikely`; all held):
`vir/verify.cpp` (1837), `vir/interpret.cpp` (2663), `include/vir/interpret.h` (157),
`vir/opcode-table.cpp` (150), `vir/known-bits.cpp` (370), `vir/facts.cpp` (333), `vir/alias.cpp` (231),
`vir/loops.cpp` (116), `vir/debug-locations.cpp` (437), `vir/layout.cpp` (227), `vir/compact.cpp` (190),
`vir/byte-shuffle.cpp` (150), `vir/synthetic-target.cpp` (373), `vir/dying-reloads.cpp` (248),
`vir/dead-values.cpp` (80), their headers, `doc/SPEC-vir.md` 7.1-7.6, 12 and 13.

Read in part: `vir/parse.cpp` (3021: 1-760, 1125-2121, 2140-2960; not 760-1125, the group, signature,
asm and data declarations), `vir/print.cpp` (1342: all but the includes), `include/vir/opcode-table.h`
(60-430), `include/vir/vir.h` (all but 140-330, skimmed).

Read around one function to settle a claim: `arch/x64/vir/calling-convention.cpp` 375-420 (division,
shifts), `arch/x64/vir/function.cpp` 575-632 (options, the second allocation), `arch/a64/vir/moves.cpp`
230-300 and `function.cpp` 630-645 (the scratch register and the frame), `codegen/vir/build-attempt.cpp`
685-715 (when the checker runs), `codegen/gen/function-builder.cpp` 1359-1369, `bin/virtest/virtest.cpp`
822-834 and 925-1012.

Not read: `vir/register-allocation-print.cpp` (360), `bin/viralloc`, the lowerings' use of the
allocation beyond the lines above (how edits, edge blocks and the save point become code is
`07-backends.md`'s and `08-x64-backend.md`'s), `vir/pass/hoist-loop-constants.cpp` (its table row only).
`doc/RESEARCH-regalloc.md` is named by AGENTS.md but is not in `doc/` (`find doc -iname '*regalloc*'`
finds nothing), so the design background was SPEC 15 alone.  `TODO.md` was grepped for each finding.

## State of the module

The allocator is a single forward pass: a backward sweep gives each value its next use and each block
its live-in list, then blocks are taken in array order, each starting from the register state of one
predecessor, with farthest-next-use eviction and a parallel move on every other edge.  That design is
fast and its correctness does not rest on the algorithm: `alloc_check` walks every allocation of every
compile (`codegen/vir/build-attempt.cpp:687-699`) with a symbolic state per location, and a failure is a
refused function, not a wrong program.  I found no path where a wrong register is read that the checker
would not see; what can slip past it is listed under ARCHITECTURE.  The price is on the other two axes.
Code quality comes from about twenty local rules with fixed numbers, each added for one program (zlib's
`hold`, `eval_A`, SQLite's dispatch loop), not from a cost model: there is no block frequency, a value
has no preferred register to come back to, constants die at every join, and a computed-goto target
starts with everything in memory.  And the checker, sized for a test tool, now runs in production with a
dense state per block.

The verifier has code for every rule of SPEC 12 and is table-driven for types and flags, but the
compiler calls it without the unit, it trusts cached analyses, and three of its phase-1 failures let
phase 2 read out of bounds.  The interpreter's integer and float semantics match the spec carefully; as
the oracle of `--equiv` it is blind where it refuses (every `Op::X86`, all exception handling) and where
the "before" run is UB.  The analyses are sound and weak; the text form loses the flags of three x86
opcodes.

## DUPLICATION

### [medium] [CONFIRMED] Liveness is computed five times around one allocation
`vir/register-allocation.cpp:770` (sweep 5: live-in lists plus loop ranges, an over-approximation),
`:3581-3606` (`alloc_spill_slots_share`: exact, iterated bit sets per block for the values with a slot),
`vir/dying-reloads.cpp` (registers live out per block, x86-64), `vir/register-allocation-check.cpp:754`
(a forward fixed point over locations), and with `-g` `vir/debug-locations.cpp:412`, which runs the whole
checker a second time through `alloc_observe`.  Each has its own successor table or iterator.  Harm:
compile time (PERF), and three notions of "live" that the code has to reconcile in comments
(`:3644-3645` "the allocator's ranges can be longer than SSA's", `register-allocation-check.cpp:375-377`).
Fix: sweep 6 already knows each block's entry and end state (`pv/pr/ps`); let it record the per-block
live-out of slotted values there, and have `debug_locations_build` take its states from the one checker
run instead of starting another.

### [low] [CONFIRMED] The value operands of an instruction are collected four ways
`register-allocation.cpp:569-599` (`alloc_insn_operands`: a per-opcode field mask, else the iterator,
without `multi` operands, 512 at most), `register-allocation-check.cpp:452-459` (the iterator, the same
`multi` rule written again, silently stopping at 512), `register-allocation.cpp:3516-3535`
(`alloc_slot_uses`) and `:1976-1984` (`alloc_value_is_read_next`).  The order must agree byte for byte
between the first two, since `operand_registers` is positional.  Fix: one `alloc_operands(f, i, out)` in
the header that allocator, checker and lowerings share.

### [low] [CONFIRMED] Small repeats inside the allocator
"This register is callee-saved, so mark it used": `:1067-1069`, `:1099-1105`, `:1620-1626`,
`:1576`.  "A free callee-saved register, one already used first": `:1459-1461`, `:2653-2668`,
`:3061-3068`.  "A parameter's argument through the predecessor's `br`": `:2030-2049`, `:2459-2480`,
`:1886-1918`.  The slot's size class as an `if` chain (`:1138-1148`).  `alloc_definition_position`
(`:1125-1128`) returns its argument.

### [low] [CONFIRMED] From the verifier, interpreter and text form
- A list's extent in `extra` is worked out in four places: `vir/verify.cpp:427-518`,
  `vir/vir.cpp:467-545` (`operand_iterator_init_lists`), `verify.cpp:1036-1043`, `:1124-1130`; the
  interpreter reads the same layouts unchecked.  One `list_extent(f, insn)` would also close BUGS V2.
- Interpreter twins: `enter_activation` (`vir/interpret.cpp:2181-2204`) and `enter_frame` (`:2359-2379`,
  only the first applies `param`'s narrow flags); `call_itself` (`:2207-2271`) and `call_function`
  (`:2393-2451`), depth limits 200 and 2000; four per-byte copy loops (`:1405`, `:1948`, `:2457`, `:2478`).
- `vir/parse.cpp`: "count, calloc, `extra_add`, free" five times (`:1766-1773`, `:1890-1900`,
  `:1932-1939`, `:2054-2061`, `:2075-2082`); the lexer writes the error record and `longjmp`s by hand
  seven times beside `parse_error_at`; the block flags are listed twice and disagree (BUGS T3).
- The bisection over debug values three times (`vir/debug-locations.cpp:83-90`, `vir/vir.cpp:858`,
  `vir/edit.cpp:29`).
- [KNOWN] Integer constants read in place in `known-bits.cpp` and `facts.cpp` (06, "nine readers").

## ARCHITECTURE

### Largest functions

| Function | Lines |
|---|---|
| `vir/interpret.cpp:1576 Machine::step` | 523 |
| `vir/register-allocation.cpp:2702 alloc_insn_assign` | 379 |
| `vir/register-allocation-check.cpp:316 alloc_check_block` | 349 |
| `vir/register-allocation.cpp:2347 alloc_block_enter` | 329 |
| `vir/verify.cpp:1540 verify` | 296 |
| `vir/slot-colouring.cpp:93 slot_colour` | 279 |
| `vir/register-allocation.cpp:770 alloc_liveness_sweep` | 277 |
| `vir/verify.cpp:520 verify_insn_check` | 277 |
| `vir/register-allocation.cpp:3940 alloc` | 245 |
| `vir/register-allocation.cpp:3537 alloc_spill_slots_share` | 197 |
| `vir/register-allocation.cpp:1664 alloc_moves_sequence` | 145 |
| `vir/register-allocation.cpp:1811 conform` | 125 |

### [high] [CONFIRMED] The allocator's quality is twenty local rules with fixed numbers, and no cost model
What decides a placement, each a separate piece of state consulted in `alloc_register_choose`
(`register-allocation.cpp:1366-1469`) or `alloc_block_enter` (`:2347-2675`): the hint (`hint[v]`), the
web's register (`wreg`), a parameter's tentative register (`treg`), the loop's homes (`loop_homes`,
`:1416-1421`), registers the loop fixes (`loop_fixed`, `:1349-1363`, at most 8 ranges), registers fixed
ahead (`:1313-1345`, a window of 48 instructions), the next instruction's fixed operands and a hint
chain of 4 (`:1424-1455`), the shift-count registers of the whole function (`operation_fixed`,
`:1463-1465`), the predecessors' vote (`:2020-2056`, 3 to 32 predecessors), loop room (`:2276-2345`,
`LOOP_SPARE` 2), preloading (`:2064-2122`, 16 candidates), "read next" (`:1963-1989`, 16 instructions of
2 successors), the late web parameter (`:2535-2580`), few or many callee-saved registers
(`VirAllocManyCalleeSaved` 8, `:2124-2149`), and the predecessor's score `s * 4 + 2 + 1 + depth * 2^20`
(`:2380-2398`).  The comments name the program each was tuned on (`:1380` zlib's `hold`, `:1434-1435`
`eval_A`, `:2976-2977` `inflate_fast`, `:2129-2134` SQLite, "their numbers; not reproducible on this
arm64 machine").  SPEC 15.6-15.8 describes about half of them.
Harm: every rule is a guard on another rule's side effect, none can be removed without a benchmark run,
and what the rules cannot see stays unseen: how often a block runs (see GENERATED CODE).  The next
program will add a twenty-first.  Smallest step that pays: one number per block (10^depth, cold 0,
`likely` taken into account) and one function `spill_cost(v) = sum over uses of weight` computed in
sweep 5, where `uw[v]` (`:640-648`) already counts uses per depth; then victim choice, preloading and
the callee-saved choice read that number, and rules that only approximate it (`alloc_victim_key`'s
2^40 step, the "passes by" tests) can go one at a time.

### [medium] [CONFIRMED] What `alloc_check` proves, and what slips past it
Proved, on every path, for every compile (`register-allocation-check.cpp`): each operand's register or
slot holds that value when read (`:500-510`, `:470-475`); edits and edge moves in sequence, an exchange
included (`:254-313`); block arguments at edges (`:606-632`); fixed operands and results, early clobbers,
the two-address rule (`:511-569`); class, `wide` registers and slot sizes (`:159-205`); written
callee-saved registers are reported (`:784-793`); private slots with `setjmp` (`:667-691`).  A spill slot
shared by two live values, a cycle sequenced wrongly, a register reassigned under a reader are all
caught at the read.  Not proved:
1. **The target's description.**  Allocator and checker both ask `fixed()`.  A clobber the lowering makes
   and the description lacks (a helper call inside an operation, a temporary of a long sequence) is
   invisible to both.  Only running the program finds it.
2. **Registers the lowerings use on their own**: arm64's x16/x17 for a large frame offset while the
   scratch register holds a value is handled by a flag and a refusal (`arch/a64/vir/moves.cpp:245-261`,
   `function.cpp:639-641`), x86-64's r10 by allocating again (`arch/x64/vir/function.cpp:610-628`); the
   checker models neither.
3. **A result placed in a clobbered register.**  The allocator may choose one (`:3020-3022`, no `avoid`)
   and the checker lets the result survive the clobbers (`:525-526` then `:570-571`).  Whether every
   lowering writes the result after its last use of a clobbered temporary is a contract nobody states
   (SPEC 15.1 says only "written after the operands are read").  [SUSPECTED]; settle by listing the
   opcodes whose `fixed()` has `clobbered` and no fixed result and reading their emitters.
4. **`dies`** (`dying_reloads_mark`, run before the check on x86-64, `function.cpp:629-630`): the checker
   never reads it, so a reload folded into its instruction whose register a later reader needs passes.
5. **The save point**: nothing checks that no callee-saved register is written and no slot touched in a
   block the save point does not dominate (`callee_first`, `save_point`); the lowering "decides, from
   the code it produced" (SPEC 15.12).
6. **Edits that are never applied**: the walk takes edits while `pos == i` (`:361`) and never asserts
   that the block's edits are used up; an edit with a position out of order is skipped with all that
   follow it.  A skipped reload shows at the read, a skipped move that the lowering still emits does not.
7. **An exchange's width**: the moves name one value; the checker swaps both states (`:298-306`).
Fix for 4 to 6, a few lines each: check `e == eend` after the block; with `dies`, clear the register in
the state after the instruction; with a save point, fail on a write of a callee-saved register or a slot
in a block it does not dominate.

### [medium] [CONFIRMED] The shared allocator knows its targets, and the scratch conflict is solved three times
`register-allocation.cpp:1654` (`f->target == vir::Target::X8664linux` decides whether the scratch
register may hold a value beside slot moves), `:2124-2149` (the callee-saved count as a stand-in for
"x86-64 or arm64").  The same conflict, a cycle through the scratch register on an edge that also moves
a slot, is then handled again in each lowering (item 2 above).  Extends 06's "Shared passes know the
target".  Fix: `TargetRegisters` says how many scratch registers a class has beside the one slot moves
need; the allocator never emits what the target cannot do.

### [medium] [CONFIRMED] The compiler's verifier runs without the unit, on cached analyses
`codegen/vir/pass-table.cpp:1394` and `codegen/vir/build-attempt.cpp:605` call `vir::verify(&f, nullptr,
...)`: `verify_asm_check` returns at once (`vir/verify.cpp:816-817`) and S2's symbol check is skipped
(`:1618`), so `-fvir-verify` (CI's flag) never checks an `asm` against its template.  `verify` calls
`dominators_build` (`:1823`), which returns the cached result when `VirValidDom` is set
(`vir/vir.cpp:782-784`), so a pass that edits the graph and forgets the bits is verified against the
graph from before it.  It also is not read-only: it refills the thread's constant table (`:1577`,
`:1652-1659`) and writes `f->scratch`, `auxiliary` and `bs[0]`, so with `-fvir-passes=verify` the next
pass finds analyses it would not have otherwise.  Fix: pass the unit at both sites; clear `f->valid` on
entry and restore it on exit.

### [medium] [CONFIRMED] One interpreter, two semantics behind ten `if (host_)`
`vir/interpret.cpp:353`, `496`, `661`, `684`, `719`, `1415`, `1776`, `1990`, `2056`, `2076`.  In the Rust
evaluator's mode a trap is UB, any stack address is in bounds, `f2s` out of range is x86's value and
unwritten bytes read 0.  The `--equiv` oracle and the evaluator will drift by edits meant for one.
Fix: a policy record (memory model, `f2s` rule, trap rule) chosen once.

### [medium] [CONFIRMED structure, SUSPECTED effect] A "loop" of `loops_build` is a range of the block array
`vir/loops.cpp:59-87`: every edge to the same or an earlier block makes a loop.  The editor appends new
blocks at the end and canon keeps the order when each block follows its immediate dominator
(`vir/vir.cpp:933-937`), so a block that jumps to an earlier join is a "back edge" with no cycle.  Each
consumer corrects alone: the allocator computes `eff`, its own depth per block
(`register-allocation.cpp:659-734`, a ninth loop analysis beside 06's eight), the layout guards its
rotation (`vir/layout.cpp:113-121`), and `vir/pass/pair-compares.cpp:129-131` and
`vir/pass/branch-sink.cpp:88-92` read `depth` as it is.  For the allocator a false loop means values
"live round" it get ranges, slots and callee-saved registers they do not need.  Settle by printing
`loops_build` for a function with a backward `goto` to a join.  Fix: a range only for an edge whose
target dominates its source (`block_dominates`, two compares).

### [low] [CONFIRMED] Linear mode cannot be reached in the compiler
`register-allocation.cpp:3956`: the pool limit is `VIR_MAX_INS` words unless `opt->pool` is set, which
only `viralloc` does.  The second sweep (`:4052-4056`) and every `a->linear` branch (17 of them) are
test-only code that the suites never run through a real target.  Either set a real limit (say 64M
words, see PERF) or delete the mode.

### [low] [CONFIRMED] Spec drift in SPEC 15
15.1 shows `opnd[24]`, no `wide`; the code has 32 (`register-allocation.h:53`) and `wide`.  15.2 lists
four edit kinds and slots of "4, 8 or 16 bytes" (also `register-allocation.h:177`); the code has six
kinds and slots to 64 bytes (`:1138-1148`).  15.6 says both "evicting writes no code ... stored once,
after its definition" and "stores are otherwise placed where a value first leaves its register": the
first is the old model.  15.6's last sentence ("at a call every value ... is evicted") contradicts step
4.  15.11 says the checker runs "whenever the verifier does"; it runs always.  The rules named under
"twenty local rules" that 15 does not have: fixed ahead, fixed around, loop homes, the vote, the
shift-count registers, `alloc_loop_fixed_leave`.

### [low] [CONFIRMED] Names
About 90 arrays of the thread are reached as `ax.sst`, `ax.tmk`, `ax.epst`, `ax.lds`, `ax.ldm`, `ax.lcs`,
`ax.wi`, `ax.wd`, `ax.apre`, `ax.tendib` (`register-allocation.cpp:58-117`); `bmark` is "no earlier
predecessor" in sweep 5 and "edge done" in sweep 6 (`:2627-2628`), `lin_off`/`lin_n` are the loop walk's
work list and then the live-in lists (`:657-658`), `wlive` is a block mark, a live count and a flag word
(`:383`, `:515`, `:487-499`).  Reuse of one array under three meanings is where the next stale-read bug
will come from.  In `verify.cpp` a mechanical rename left `vir_alloc_check_failure_add` (`:433`, `:1337`,
`:1367`), `vir_alloc_checker` (`:670`), `vir_alloc_stamp_next` (`:1336`) for unrelated locals; in
`include/vir/layout.h:20` the next block is called `vir_parse_token_next`; `print.cpp` has `selected`,
`selected_2`, ... one per rewritten conditional.  Ternaries, against the house rule, remain in
`register-allocation.cpp` (`:299`, `:624-633`, `:1461`, `:2599`, `:3042`), `synthetic-target.cpp`,
`parse.cpp`, `print.cpp`.

### [low] [CONFIRMED] Smaller ones
- `viralloc`'s synthetic target misses five paths the real ones use: `wide` registers
  (`vir/synthetic-target.cpp:341`), `asmgoto`, an `invoke`'s result register (`:214-216`), a fixed
  operand that is the only clobber (x86-64's `switch` in r10), tied vector operations.
- `vir/dying-reloads.cpp:104-108` lists the opcodes x86-64 lowers to nothing; it must match that
  lowering exactly and lives in the shared module.
- `vir/compact.cpp:164-168` turns an operand that names a removed instruction into value 0 with no
  report.  Fix: `VBUG`.
- Stale headers: `vir/facts.cpp:2,10-11`, `vir/loops.cpp:2-7`, `vir/layout.cpp:2`, `vir/verify.cpp:2-3`
  (no G, E or M2 rules), `vir/interpret.cpp:7`.

## OWNERSHIP

### [low] [CONFIRMED] Stamps that wrap are cleared for part of their array, or not at all
`register-allocation.cpp:1073-1080`: when `sgen` wraps, `estamp` is cleared for the current function's
`insn_count` entries only, and `tmk`, stamped with the same number (`:1831`, read at `:1844`), is never
cleared; `:1671-1675` clears `lcs`/`lds` for the current function's `256 + spill_count` only.  Entries
above that keep stamps of earlier, larger functions, which can equal a new stamp: `conform` would then
take a value as being in the predecessor's end state.  It needs 2^32 stamps on one thread (about three
per block), so only a compile server that lives for days reaches it, and the checker turns it into a
refusal.  Extends 06's "A wrapped stamp clears 1 GiB" (`bgen`, now `:2355-2358`; `mark` has the same
1 GiB clear at `:4084-4089`).  Fix: 64-bit stamps for all five.

### [low] [CONFIRMED] `alloc_block_enter` reads a register byte that this function has not written
`:2550-2569`: for a parameter that is only passed on by its own block's `br` to a parameter of the same
block (`t->a <= b` includes `b`), `ax.opr[ax.boff[t->a] + x]` is read for a parameter `x > j` that has no
byte yet: it holds what an earlier function left there.  The byte is used only as a preference and the
register must be free, so the allocation stays valid, but it depends on what the thread compiled
before: a pure swap loop (`b(p1, p0)`) can get different registers in two builds, against the
byte-for-byte harnesses.  Fix: `t->a < b || x < j`.

### [low] [CONFIRMED] `alloc` can fail with an empty message
`:3841-3842`, `:4153-4154`: when `alloc_stores_hoist` cannot `malloc`, `alloc` returns false with
`a->failed` unset and `error_message` empty, so the function is refused for no stated reason;
`alloc_spill_slots_share` in the same situation returns quietly and only the frame grows (`:3550-3551`,
`:3577-3579`).  [KNOWN in part] 06, "malloc per function beside their reservations".  Fix:
`common::out_of_memory()` in both.

### [low] [CONFIRMED] From the analyses
- `alias::slot_may_be_written` answers "no" for a `memcpy` into the slot when handed the
  `copies_followed` escape array (`vir/alias.cpp:214-217`); its two callers pass the default array, five
  other passes build the other one, and nothing ties array to question.
- [KNOWN] `AllocOut`, `loops_build`'s result and `slots_escaping`'s buffer are the thread's arrays, valid
  until the next call (06, thread-locals).
- `vir/parse.cpp`: the vectors local to `parse_insn` (`:1795`, `:1855-1856`, `:1910`, `:1917`,
  `:2037-2038`) and to `parse_function_finish` (`:2387-2402`) leak on every `longjmp` of an error.

## PERF

### [high] [CONFIRMED by reading, not measured] The allocation check runs on every compile with a dense state per block
`codegen/vir/build-attempt.cpp:687-699` (unless `vir_aid.no_check`).  `register-allocation-check.cpp`:
one `calloc` of `(256 + spill slots) * 4` bytes per block (`:737`), a `memcpy` of that size per block
visit (`:760`) and per edge (`:601`), a loop over all locations per edge to meet (`:649-653`), `fixed()`
called for every instruction whatever `operand_fixes` says (`:441`), three more `calloc`s of 4 bytes per
instruction (`:718`, `:725-726`), and a second full round whenever a debugger wants locations
(`vir/debug-locations.cpp:412`).  n = (blocks + edges) x (256 + slots).  A small function pays about
1 KB cleared and 2 KB copied per block, against a budget of 60 to 200 ns per instruction for the
allocation itself (SPEC 22.1); a function of 20,000 blocks with 500 spill slots allocates 60 MB and
copies about 180 MB per round.  At most 128 of the 256 register bytes exist and most slots are empty in
most blocks.  Fix, in order: index only the allocatable registers of the target (two `popcount`s);
keep entry states as (location, value) lists of what is set; skip the `fixed()` call for opcodes the
table clears (and check the table once per target, not per instruction, `:442-451`).

### [medium] [CONFIRMED by reading, not measured] Choosing a register asks the target about up to 49 instructions
`register-allocation.cpp:1313-1345` (`alloc_registers_fixed_ahead`): each `alloc_register_choose` walks
up to 48 instructions ahead and calls `alloc_fix_get` for each (a 72-byte record cleared, then the
target's function through a pointer when the opcode is in `operand_fixes`: on x86-64 nearly every
arithmetic opcode, since they are tied), and `:1424-1428` asks once more for the next use.  `choose`
runs for every result, reload and displaced value.  Sweep 5 has already asked about every instruction
(`:856`).  Fix: sweep 5 stores each instruction's fixed registers as two 64-bit masks (or one byte
"none"); the window then ORs masks, with the value's own operand taken out by its use chain.

### [low] [CONFIRMED] Scans whose n is the function
- `alloc_invoke_proj_first` (`:3086-3104`) walks all blocks for each `proj` of an `invoke`
  (`:3119-3130`): blocks x such projections, and every C++ call that returns two registers under
  exceptions has two.  `alloc_value_block` (`:285`) is the bisection.
- `alloc_webs_loops_trim` (`:462-482`): for each member with a loop range, every member of its web
  (4096 at most) with a list walk each: members squared per web.
- `alloc_stores_hoist` (`:3834-3848`) `malloc`s and fills 16 bytes per instruction for every function
  that has a loop, before it knows whether any store is in a loop.  Fix: return when
  `statistics.stores + edge_stores` is 0.
- Sweep 5 enters each successor's live-in list value by value (`:804-818`): edges x live values, the
  price of having no bit sets; the pool limit of 2^28 words (1 GiB) is the only bound.
- x86-64 allocates a function twice when one edge move names the scratch register
  (`arch/x64/vir/function.cpp:610-628`).

### [low] [CONFIRMED] Verifier, interpreter, analyses
- `vir/verify.cpp`: about nine sweeps over the instructions; E4 scans all instructions per `ehtypeid`
  (`:1117-1133`), C6 clears and scans all blocks per `ibr` (`:1339-1361`); a `malloc` per function with
  slots (`:372`).  Matters once PLAN-robustness runs it on every compile.
- `vir/interpret.cpp:625`: every load scans the unit's symbols until a literal was seen (`in_literal`
  returns early only below `SYMBOL_BASE`, `:608`); `:2318-2334` copies a whole symbol byte by byte through
  a hash lookup on first touch, outside the step budget.
- `vir/debug-locations.cpp:324-328` (3 x instructions x (256 + slots)), `:299-309` (blocks x variables x
  256), `:343-366` (instructions x variables): the header names the first only.
- `vir/known-bits.cpp:318-340`: a loop counter rises one bit a sweep and never settles, so every
  function with a loop spends the whole budget (five to six sweeps) for the facts two would give.
- `vir/parse.cpp:2441-2450`: an `icmp` against an untyped constant scans every fixup of the function.
- [KNOWN] `value_leading_zero_bits` at depth 24 (06).

## MEMORY

- [medium] [CONFIRMED] The checker's entry states: blocks x (256 + slots) x 4 bytes, live at once, on
  every compile (PERF, first note).  30,000 blocks and 2,000 slots: 270 MB.
- [low] [CONFIRMED] `alloc_spill_slots_share` gives up without a trace when its bit sets would pass 128 MB
  (`register-allocation.cpp:3564-3567`): the largest functions, where sharing matters most, keep one
  slot per ring entry.  Its ten arrays are `malloc`ed per function ([KNOWN] 06).
- [low] [CONFIRMED] `alloc_stores_hoist`: 16 bytes per instruction per function with a loop (`:3834`).
- [low] [CONFIRMED] `vir/debug-locations.cpp:387-408`: seven arrays, the entry table 4 x blocks x
  variables bytes (64 MB at its own limit); above 16M pairs it returns no locations and no message
  (`:396-400`).
- [low] [CONFIRMED] The interpreter's pool of multi results only grows within a frame
  (`vir/interpret.cpp:1633`, `:1513`, `:2514`, `:2441-2444`): a loop of 128-bit multiplies takes 64 bytes
  a step, over 1 GB at the Rust evaluator's 20,000,000 steps (`frontend/rust/evaluate.cpp:356`).
- [KNOWN] `slot-colouring.cpp` takes 256 MB at 1M instructions and 1,024 slots: TODO.md R24-13.
- [KNOWN] The allocator's reservations (about 110 GiB of address space a thread): 06.

## GENERATED CODE

Where the code will be worse than a good linear scan's or LLVM's greedy allocator's, by reading the
decisions.  None of this was measured.

### [high] [CONFIRMED] Eviction and placement do not know how often code runs or what a spill costs
`register-allocation.cpp:1222-1246` (`alloc_next_use_distance`): the distance is a difference of
instruction indices in array order, plus 100000 per loop left; `:1268-1276`: a value with no use at the
current loop depth goes first; `:1486-1489`: at equal distance a constant first.  Missing against
LLVM's spill weights (uses x block frequency / range size):
- frequency: a use in an `else` arm written next in the array is "near" though the path being
  allocated never reaches it; a use ten instructions on in a block that runs once ranks before one
  forty instructions on in the inner loop's next block.  Depth enters only as all-or-nothing
  (`alloc_loop_uses` is tested against 0), and `uw` caps depth at 3 and a count at 255 (`:640-648`).
  `brif`'s `likely`/`unlikely` have no reader in the compiler and one writer
  (`vir/pass/math-calls.cpp:113`), so `__builtin_expect` and the kernel's `unlikely()` reach nothing.
- cost: a victim that is already in its slot (`alloc_value_is_stored`) costs no store and one whose
  next use may be memory costs no reload, yet both rank by distance like any other.
Better: the per-block weight and `spill_cost` of ARCHITECTURE's first note; victim = least cost of
(store if not stored) + (weight of the next use), ties by distance.

### [high] [CONFIRMED] A value has no register to come back to, so loop edges carry moves every round
A block starts from one predecessor's state (`:2370-2426`); every other edge gets a parallel move
(`conform`, `:1811-1935`), and a back edge always does, since the header's state was fixed before the
body was seen.  When pressure in the body evicts a value that is live round the loop, its reload takes
whatever `alloc_register_choose` finds (`:1366-1469`): the hint, the web's register, then any free one.
Nothing remembers the register it had at the header (`treg` and `wreg` exist for block parameters
only), so the back edge moves it back, each round; if it ended the body in its slot the header's
register is loaded on the edge, each round; and when the latch ends in `brif` the edge is critical and
the moves get a block of their own with a jump (SPEC 15.3).  LLVM's allocator gives one interval one
register and splits around the region of pressure instead.  Smallest fix: at a loop header's entry
snapshot (`:2611`) record `home[v] = register` for the values in it; `alloc_register_choose` takes
`home[v]` when free, before the web's register; `alloc_register_victim_find` prefers a victim that is
not in its home.  The same array serves a join's other arms.

### [medium] [CONFIRMED] A block reached by computed `goto` starts with every value in memory
`:971-974` (every value live into a `VirBlockFlagAddr` block gets `NeedsSlot`: stored at its
definition), `:2370` and `:2452-2453` (the entry state is empty, parameters get no register).  In a
threaded interpreter (labels as values: the kernel's BPF interpreter, CPython, most bytecode loops
written for GCC) every handler reloads the program counter, the stack pointer and the accumulator and
every definition stores them.  clang keeps them in registers across `indirectbr`.  Better: one entry
state shared by all targets of an `ibr` (taken from the first `ibr` laid out), so the edges need no
moves; values that do not fit it stay in slots as now.

### [medium] [CONFIRMED] Reloads are per round when a loop is entered under pressure
A value that reaches a header in its slot is brought into a register on the entering edges only by
`alloc_loop_values_preload` (`:2064-2122`): at most 16 candidates, not in linear mode, and only while
`used + extra + 1 < registers`, where `extra` comes from `maxp`, the largest live set anywhere in the
loop, so one crowded block (the arguments of a call on a rare path) denies a register to a value the
hot path reads every round.  In a loop with a call only callee-saved registers count.  Otherwise the
body reloads at the first use of each round.  There is no splitting: the value cannot be in a register
through the hot part and in its slot across the crowded part except by the accident of eviction order.
Better with a frequency: reload on the entering edge whenever weight(uses in loop) exceeds the weight
of what must be evicted there.

### [medium] [CONFIRMED] Constants and addresses are made again after every join
`livein` (`:1996-2006`): a constant stays in a register across an edge only into a block with one
predecessor, or into a loop header when its next use is inside (SPEC 15.9); the preload skips constants
(`:2080`).  "Constant" includes `symaddr`, `slotaddr` and `labeladdr` (`include/vir/vir.h:924-927`).  So
after each `if`/`else` a 64-bit constant (up to four instructions on arm64), a global's address
(`adrp` + `add`) or a float constant (a load) used on both sides and behind is materialized up to three
times, and in a loop body with a branch once per round behind the join.  The pass `hoist-loop-constants`
(`codegen/vir/pass-table.cpp:501-506`, "an innermost scalar loop's constants") covers the innermost
loop from outside the allocator; outer loops and straight-line joins are not covered.  Better, and free:
keep a constant in the entry state when every placed predecessor ends with it in the same register (the
intersection `alloc_landing_pad_enter` already computes, `:2157-2176`).

### [medium] [CONFIRMED] A callee-saved register is taken without weighing its price
`:1456-1462`: any value that lives across a call outside cold blocks takes a free callee-saved
register, preferring one the function already uses.  The first use of a register costs a save and a
restore on every path through the function (unless the save point moves, 15.12); a value read once
behind one call would cost one store and one load on that path only.  x86-64 at `-O0` works around it
by removing the callee-saved registers altogether (`arch/x64/vir/function.cpp:586-589`, "ackermann's
M - 1").  The flag is one bit (`VirAllocFlagCrossesCall`); how many calls, how many uses behind them
and where is not asked.  What is right already: calls in cold blocks do not count (`:880`), and a
call on a rare path of a loop spills around itself (`alloc_runs_every_round`, `:739-753`).  Better:
first use of a callee-saved register only when weight(uses behind calls) > 2 x weight(entry).

### [medium] [CONFIRMED] Frame size: stack colouring stops at 1,024 slots and knows no lifetime starts
`vir/slot-colouring.cpp:26`, `:108`: with more than 1,024 slots nothing is coloured at all, which is the
inlined C++ function where it matters (the kernel checks frame sizes; recursion pays per frame).
`:8-12`: without lifetime markers "a loop keeps a slot it accesses live through the whole loop", so two
temporaries of consecutive scopes in a loop body always interfere, where clang shares them through
`lifetime.start`.  The allocator's own spill slots have the size cut of MEMORY.  Better: a store that
covers the whole slot starts a lifetime (the slot is dead before it on that path); above the limit,
colour the 1,024 largest slots instead of none.

### [low] [CONFIRMED] A cycle's temporary may be a callee-saved register nothing else uses
`:1737-1750`: to break a cycle on an edge the lowest-numbered allocatable register that the target's
entry state does not hold is taken, whatever it is; `alloc_move_add` then marks it used (`:1620-1626`).
On x86-64 the order is rax, rcx, rdx, rbx (`arch/x64/codegen/x64-internal.h:25-28`), so with the first
three busy rbx is saved and restored for one move, also in front of a save point.  Fix: try
`~callee | used_callee` first.

### [low] [CONFIRMED] Hints are one per value and stop at untied copies
`hint[v]` is one word (`:937-940`, the use nearest the definition wins); a tied result's hint goes to
operand `a` only (`:873-876`), not to the second operand of a commutative operation; nothing carries a
hint through `trunc`, `bitcast` or an untied `ext` on arm64 except the `ext` special case
(`:2968-2980`); an argument that lives past its call is not hinted to the argument register
(`:934-937`), which is right, but then each call copies it.  LLVM's coalescer would join the copy
chains.  Low because the lowerings fold many of these copies before allocation (SPEC 15.13).

### [low] [CONFIRMED] Block layout, branch hints and the analyses the lowerings ask
- Layout is the array order, one rotation and a cold sink (`vir/layout.cpp:128-162`, `:190-199`); no
  probabilities, no chains, tail duplication only of a lone `ret`, `br` or two instructions
  (`:204-225`).  An `if (unlikely(err)) {...}` stays in line unless its block traps or calls a
  `noreturn` function (`vir/pass/cold-blocks.cpp:2-13`).  Fix in steps: static probabilities on `brif`
  (back edge, null compare, `likely`), then greedy chains in `layout_order`.
- `vir/known-bits.cpp:209-213`: a counter is "nothing known", no fact uses `nsw`, none for `neg`, `not`,
  `sdiv`, `srem`, `umulhi`, `bswap`, `rotl`, `proj` or a call's result; its one user can never drop the
  `ext` of an `int` index.
- `vir/alias.cpp:97-113`: a local array indexed by a variable (`ptradd` of a `slotaddr`) counts as
  escaped, so every call "may write" it; by design (`include/vir/alias.h:6-11`), and the module's largest
  precision gap.
- `vir/facts.cpp:187-242`: big-endian byte assembly is matched by instruction position, for x86-64 only.
- `vir/compact.cpp:140-146`: a debug value whose instruction a pass replaced becomes "optimized out"
  because `function_compact` takes no replacement map (`vir/pass/redundant-extensions.cpp:131-137`).
- [KNOWN] TODO.md, "Spills of vectors" (`lowp::evenly_spaced_gradient`: 11 against clang's 8).

## BUGS

### Allocator

#### A1 [medium] [CONFIRMED] An instruction with more than 512 value operands refuses the function
`register-allocation.cpp:263-267`, `:592-595`; the checker has the same 512
(`register-allocation-check.cpp:326`, `:453`).  A `br` counts its block arguments, so a join or loop
header with over 512 parameters (a large generated function after slot promotion) is "VIR: allocation failed: more than 512 operands";
`test/asm-clang/gcc-gcc.target_aarch64-stack-check-prologue-18.c.expect:4` records exactly that as the
expected outcome.  Not in TODO.md (R24-3 is the 64-parameter case of another pass).  Fix: read the
operands where sweep 5 already put them (`ostk`), and size `register_bytes`/`operand_state` from the
thread's reservation.

#### A2 [low] [CONFIRMED] arm64: a slot cycle on an edge in a function with a large frame is refused
`:1784-1785`: when a cycle has no free temporary and the pending move touches a slot, the scratch
register is used whatever `alloc_scratch_may_hold` said (that test only chooses between exchange and
scratch for register cycles, `:1752-1757`).  arm64 then needs x17 for frame offsets and data at once,
sets `frame_is_at_risk` (`arch/a64/vir/moves.cpp:245-261`) and fails with `large_frame_scratch` when the
frame passes about 3.9 KB (`arch/a64/vir/function.cpp:639-641`).  Needs two values exchanged through one
slot on an edge (web members in a swap) and a big frame: rare, but a refusal with no source-level
cause.  Fix: break a slot cycle by storing to a fresh spill slot, which needs no register.

#### A3 [low] See OWNERSHIP: the unwritten register byte (`:2550-2569`), partial stamp clears
(`:1073-1080`, `:1671-1675`), the empty failure message (`:4153-4154`).

#### A4 [low] [SUSPECTED] A result in a register the instruction also clobbers
ARCHITECTURE, "what slips past", item 3.  For x86-64's division and wide multiply the description is
complete (`arch/x64/vir/calling-convention.cpp:375-399`: fixed result, both registers clobbered), so no
case is known.

No finding, though looked for: a fixed operand whose register holds another operand still to be placed
(the ordering loop `:2770-2837` and the copy rule are right); a live value moved into a register the
instruction reads (`lock` covers every operand register in `alloc_clobbers_apply`, `:1566-1568`); an
exchange redirecting readers (`:1760-1782`); a hoisted store against slot sharing (sharing runs after
hoisting, `:4153-4160`, and makes a store meet everything live at it, `:3644-3657`, `:3660-3675`); values
in registers across an unwind edge (only what every earlier invoke leaves, none if an invoke is laid
out behind the pad, `:2157-2192`).

### Verifier

#### V1 [medium] [CONFIRMED] `-fvir-verify` never checks inline assembly or symbols
ARCHITECTURE ("without the unit").  And with the unit A4 is close to off for the compiler's own form:
when any descriptor has bits above the low byte the count rule and the memory-operand rule are skipped
(`vir/verify.cpp:829-836`, `:844`, `:878`), and output descriptors are never compared with the template
(`:859-886`).  The kernel's inline assembly is in effect unverified.

#### V2 [medium] [CONFIRMED] Three phase-1 failures do not stop the verifier, and phase 2 then reads out of bounds
`is_stopped` is set only at `:515`, `:1700`, `:1706`.  T1 "cannot have result type" returns before the
list range check (`:542-549`); T2 "operand is not a value" (`:566-572`, `:596-603`) and S4 "more
parameters than instructions" (`:1721-1727`) report and go on.  Phase 2 then indexes without checks:
C3 (`:1306-1310`), A1/A2 (`:923`, `:954-956`, `:982`, `:997-999`), C5 (`:1013-1017`), C6 (`:1336`), A4
(`:813`).  A pass bug that leaves a list entry past `insn_count` crashes the verifier that was run to
report it.  Fix: set `is_stopped` on every T1, T2 and S4 failure of the per-instruction loop.

#### V3 [medium] [CONFIRMED in code, effect SUSPECTED] F1 (no floating point) does not cover vectors
`:1424`, `:1434` test `F32`, `F64` and `fconst` only; an `i32x4` value in a `VF_NOFP` function passes,
though it needs SIMD registers (`-mgeneral-regs-only`, the kernel).  Whether the vectorizer is kept off
such functions elsewhere was not settled (no reader of `VirFunctionFlagNofp` in `vir/pass/` or
`codegen/vir/` by grep).  Fix: `type_is_vector` in F1.

#### V4 [low] [CONFIRMED] Rules with no check, by opcode
- T3: `barrier` kinds 5-7 pass (mask 7, `include/vir/opcode-table.h:274`; the spec has 0-4); alignment is
  whatever the 4-bit field holds.
- T6: a `proj` of `asm`/`asmgoto` has its index checked, not its type (`:778-787`).
- No rule at all: the immediates of `prefetch`, `tlsaddr`, `hint`, `debugtrap`, `x87`, and `c` of
  `Op::X86` (operand kinds `Any, Any`: any two values and any code verify); `va_arg`'s group words
  (bounds only, `:505-508`); `landingpad`'s flag word and clause symbols; that x86-only opcodes appear
  only in x86-64 functions (`verify` has no target; arm64's lowering has no case for `fmin`,
  `vshuffle`, `vjoin`, `vhalf`, `vconst`, `umulwide`, `rotl` by grep).
- `vshuffle`: bounds and each choice at most 32 (`:477-483`), not that `byte-shuffle.h` can classify it.
- `vconst`, `vjoin`, `vhalf`, `fmin`, `fmax`, `umulwide`: what the table and T6 give is enough.
- Vector shift counts: T2 wants a constant (`:658-665`), no range; see I3.
- A1 refuses a call of over 1,024 argument words and tests `sizeof(want)` (`:916`, `:938`).

### Interpreter (the oracle of `virtest --equiv`)

#### I1 [medium] [CONFIRMED] `FunctionBuilder::convert` relies on an `f2s` the spec calls immediate UB
`codegen/gen/function-builder.cpp:1359-1369`: float to `u64` on x86-64 emits `f2s(a)` and
`f2s(a - 2^63)` unconditionally; for `a >= 2^63` the first is out of range, immediate UB by SPEC 7.3.
A pass may assume it never happens, `--equiv` sees UB in the "before" run and compares nothing
(`bin/virtest/virtest.cpp:981`), and the interpreter has an exception in compile-time mode only, for
`i64` only, with x86's value on every target (`vir/interpret.cpp:1774-1779`; arm64's `fcvtzs`
saturates).  Fix: an `f2s` form whose out-of-range result is the target's (a flag), computed in both
modes; or select on the compare before converting.

#### I2 [medium] [CONFIRMED] What the oracle cannot see
- It refuses `asm`, `asmgoto`, `va_start`, `va_arg`, `setjmp`, `longjmp`, `frameaddr`, `retaddr`,
  `fpcontrol`, `invoke`, `landingpad`, `resume`, `ehtypeid`, `htrunc`, `x86`, `x86dot`, `x86gather`,
  `x87`, all of `i64x8` and most of `i64x4` (`:2083-2085`, `:1590-1595`); "unsupported" on either side is
  inconclusive (`virtest.cpp:983-985`).  So every C++ function with exceptions, and every x86-64
  function behind the `x86-operators` row, is outside `--equiv`, with every row after it.
- UB in the "before" run passes without comparing; flags are immediate UB, as the spec says.
- Alignment is never looked at: a pass that raises an alignment wrongly is invisible, and x86-64 makes
  a 16-byte load a faulting memory operand from it (`arch/x64/vir/folds.cpp:646-650`).
- Semantics that match spec and lowerings, checked: shift counts masked (`:937`), division by zero UB,
  `sdiv` minimum by -1 ([KNOWN] R24-82), `fmin`/`fmax` as `a < b ? a : b` (`:1102-1109`), which is what
  `minsd` with `a` tied computes, `f32` in `float`, narrow results truncated.

#### I3 [low] [SUSPECTED] Vector shift counts at or above the lane width: three behaviours
The interpreter gives 0 for `lshr` (`:1332-1336`) and masks for `shl` and `ashr` (`:1337-1343`); x86's
`pslld` gives 0 and `psrad` fills with the sign; a scalar shift masks.  If the vectorizer copies a
scalar count of 32 or more to a vector `shl`, the oracle agrees with the scalar and x86 computes 0.
Settle by reading whether `vir/pass/vectorize.cpp` (cases near `:1074-1083`) tests the count.  Fix: T2
"count < lane bits" and one sentence in 7.5.2.

#### I4 [low] [CONFIRMED] Compile-time evaluation: uninitialized reads and overruns between slots are silent
`:2339-2340` (any address of the live stack is valid), `:2363-2367` (slots are contiguous), `:2655`
(unwritten bytes read 0); `enter_frame` does not clear the `written` bits of a reused frame
(`call_itself` does, `:2241-2248`).  A Rust constant whose evaluation reads uninitialized memory gets a
value, not an error.  Smaller: `hext` of a NaN loses its payload (`:202-204`); `store` would copy 64
bytes from a 32-byte array for `i64x8` (`:1864-1871`), unreachable today.

### Text form

#### T1 [medium] [CONFIRMED] `x86dot`, `x86gather`, `x86gathermask` lose their flags in the text form
`include/vir/opcode-table.h:358-375` gives them flag masks; `vir/print.cpp:414-516` has no case and
`vir/parse.cpp:1369-1387` no name.  An `x86dot` with `VirInsnFlagDotFma` prints as a plain `x86dot` and
reads back as `vpdpbusd`; a gather loses its scale.  Every unit dumped behind the vectorizer on x86-64
and read by `virtest` is another function, and the verifier accepts it.  Fix: names for the bits, or
`flags N` for a standard-form row whose mask is not 0.

#### T2 [medium] [CONFIRMED divergence, SUSPECTED effect] A `memcpy` whose source alone is aligned reads back with an aligned destination
`print.cpp:476-482` prints the destination's alignment only when it is not 1; `parse.cpp:1410-1423`
takes a single `align` as both.  Fix: print the destination's whenever either is set.

#### T3 [low] [CONFIRMED] Smaller ones
- `b7 short:` does not parse: `parse.cpp:2789-2797` lacks `short` among the tokens that start a block
  header, though `:2251` reads it and `print.cpp:1049` writes it.
- The block and `extra` limits are checked after the write (`parse.cpp:2601`, `:2619-2626`, `:2523`):
  2^24 block headers write past the reservation, against "never crashes".
- `@sym-9223372036854775808` negates INT64_MIN as a signed number (`parse.cpp:1197-1200`): UBSan halts.
- Names over 511 bytes are cut by the printer (`print.cpp:61-74`), so two long names can print as one.
- `vir/synthetic-target.cpp:190-192` writes past `operands[32]` for an asm with more inputs (`viralloc`).

## Not settled

- Nothing here was measured; the PERF notes on the checker and on `alloc_registers_fixed_ahead` need
  one `perf` run of a large TU to rank them against the pass pipeline's known cost.
- How the lowerings place edge blocks, hoisted stores and the prologue at a save point was not read;
  "what slips past" items 2, 3 and 5 are stated from the allocator's side only.
- Whether false loops (ranges without a cycle) occur often enough to matter to the allocator.
- `parse.cpp:760-1125` is unread.
