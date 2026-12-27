# VIR pass bodies and the builder (`src/vir/pass/`, `src/vir/inline.cpp`, `src/codegen/vir/`) — review notes

Commit: main at 0482f43e06.  A review by reading: nothing was built, run or probed.  It continues
`06-vir.md`, which covered VIR's format, the pass interface and the pipeline but not the pass bodies or the
builder's `lower-*.cpp`.  Findings of `06-vir.md`, `07-backends.md` and the day reports
(`doc/review-2026-12-24/vir-passes.md`, `skia-speed-5.md`) are not repeated; where one is extended it is
named.  The register allocator, verifier, interpreter, known-bits, alias and loop finders belong to another
reviewer and were opened only for context.

Tags: `[high|medium|low]`, then `[CONFIRMED]` (read in the code, both sides), `[SUSPECTED]` (with what
would settle it) or `[KNOWN]` (already in `TODO.md` or `doc/`).

## Coverage

Read in full:

- `src/vir/pass/simplify/rules.cpp` (2233), `value-numbering.cpp` (887), `load-forwarding.cpp` (491),
  `simplify-internal.h`; `src/vir/pass/simplify.cpp` (1145).
- `src/vir/pass/slot-promotion.cpp` (1367), `if-conversion.cpp` (601).
- `src/vir/pass/hoist-loop-loads.cpp` (152), `loop-carried-loads.cpp` (208), `null-checks.cpp` (151).
- `src/arch/x64/vir/switch.cpp` (125) and `src/vir/alias.cpp` (231), for context only.

Read in part (lines):

- `src/vir/pass/vectorize.cpp` (4546): 1-135, 925-1460 (legality, access classes, dependences), 2672-3030
  (lane choice, header parameters, exit test, preheader, trip count), 3716-3897 (cost, `loop_vectorize`).
  About 1300 lines; the code generation of the vector body (1460-2670, 3030-3700) and the byte-OR
  reduction (3900-4546) were not read.
- `src/vir/inline.cpp` (834): 28-200, 440-580, 770-834 (shape, site search, cost).  The copier in between
  was not read (`06-vir.md` read the file in full).
- `src/codegen/vir/build-attempt.cpp` (777): 1-600 (the inlining decision and its thresholds).
- `src/vir/pass/loop-accesses.h` (303): 60-160.
- `src/codegen/vir/lower-value.cpp` (3694): 1-130, 290-640, 3200-3305 (conversions, registers, integer
  binary and unary, extension, compare and branch, float binary with contraction).  The wide-integer,
  `_BitInt`, vector and x86 builtin parts (640-3200, about 2500 lines) were only outlined.
- `src/codegen/vir/lower-memory.cpp` (1210): 205-580 (slots, addresses, load, store), 928-1210 (copy, zero,
  locals).  `variables.cpp`: 1-40.  `pass-table.cpp`: 100-262 and the list of row names.
- `src/codegen/gen/function-builder.cpp` (2182, the C++ side's builder): 869-927, 1165-1190, 1440-1484 and
  its function list.  `frontend/cplusplus/sema2/lower/statements.cpp`: 486-522 (switch).

Header comment only, body not read (what each pass says it does, not whether it does it):
`slot-forwarding`, `slot-copies`, `slot-address-loads`, `dead-stores`, `overwritten-stores`,
`merge-stores`, `unread-stores`, `aggregate-copy`, `condition-merge`, `thread-branches`, `switch-values`,
`hoist-loop-values`, `hoist-loop-constants`, `hoist-loop-addresses`, `rotate-loops`, `unroll`,
`unroll-branches`, `unroll-counted`, `unroll-two`, `delete-loops`, `induction-offsets`,
`pointer-inductions`, `loop-bases`, `count-down`, `step-compare`, `loop-pairs`, `tail-recursion`,
`dead-params`, `constant-division`, `math-calls`, `factor-sums`, `narrow-parameters`.  Every statement
below about these passes is from the comment and is marked so.

Function list only: `simplify/lanes.cpp` (414), `lower-call.cpp` (2167), `lower-control.cpp` (688),
`lowering-driver.cpp` (659), `exceptions.cpp` (371), `lower-soft-float.cpp` (1096).

Not opened: `lower-asm.cpp` (1561), `debug-values.cpp`, `builtins-bit.cpp`, and the passes not named above
(`pair-*`, `wide-*`, `lane-*`, `float-*`, `vector-*`, `slot-halves`, `demanded-bytes`, `tested-values`,
`cold-blocks`, `join-blocks`, `branch-sink`, `load-sink`, `increment-sink`, `redundant-extensions`,
`address-*`, `row-offsets`, `rotate-form`, `carry-placement`, `block-order`, `trivial-parameters`).

Absence claims ("no rule for X") rest on reading `rules.cpp` in full plus `rg` over `src/vir/` and
`src/codegen/`; a rule under an unexpected name in an unread pass would escape that.  The two day reports
were searched for the identifiers of each finding here, not read.

## State of the module

The optimizer is not a small set of general analyses with transformations on top.  It is about ninety
narrow passes, most of them written from one benchmark's loop (zlib's `deflate_fast`, Stockfish's NNUE
update, Skia's memset and point bounds, TSVC's s1351, Treesort's `Insert`; the header comments say so) and
matching that loop's shape: one preheader, one latch, a header that ends in a `brif`, a counter that starts
at a constant.  Each such pass is careful.  In the roughly 9000 lines read in full I found one use before
definition that I could not rule out (if-conversion) and one over-wide assumption (null-checks); the
overflow, sign and trip-count arithmetic I checked case by case held everywhere else.  The price of the
approach is coverage: the general forms (SCCP, partial redundancy, loads at joins, stores out of loops,
unswitching, SLP, interprocedural facts) are missing, and code that does not look like the benchmark gets
nothing.

Three things limit the generated code more than any missing pass:

1. Slot promotion leaves in memory every field that is read in a block a landing pad reaches.  In C++ that
   is every local that a catch handler's continuation or an inlined cleanup reads.
2. On arm64 value numbering of integer expressions stops at the block's end, and on both targets no pass
   moves a compare, so the dominator-scoped table is in effect an x86-64 feature.
3. The front end that matters (C++) gives VIR less than C does: no alias tags, no `pure`/`const` on calls,
   one `switch` instruction that the lowerings turn into a linear chain, and an inliner that counts
   instructions of the unoptimized callee.  C gets its switch strategy, its identities, its repeated
   subexpressions and its inlining on the AST (`codegen/opt/`, the walker), which C++ never passes through.

The builder for C emits a deliberately naive form (every walker register that crosses a block and every
scalar local goes through a private slot) and depends on `promote`, `slot-forwarding` and `simplify` to
undo it.  That is a sound division of labour, but it makes those three passes load-bearing at `-O1` and
makes point 1 above expensive.

## DUPLICATION

### [low] [CONFIRMED] `value_is_boolean` twice

`if-conversion.cpp:227` and `simplify/rules.cpp:121` both decide whether a value is 0 or 1 (a compare, an
`and` of two such, a constant), with different depth limits.  Harm: the two drift; if-conversion already
knows fewer forms.  Fix: one function in `include/vir/pass.h` next to `removable`.  (The integer-constant
readers are `06-vir.md`'s finding.)

### [medium] [CONFIRMED] The peepholes exist three times, each with a different set

Integer identities and strength reduction live in (a) the C walker on the AST (`codegen/opt/identity.cpp`,
`mulconst.cpp`, `mulshift.cpp`, `divpow2.cpp`, `sdivpow2.cpp`, `double-unary.cpp`, `xor-not.cpp`), (b) the
builders (`lower-value.cpp:415-425`: `mul nsw` by a power of two becomes `shl`;
`gen/function-builder.cpp:1181` `divide_by_power_of_two`), (c) `simplify/rules.cpp`, and a fourth small
set in `value-numbering.cpp:488-660` for `fold-constants` at `-O0`/`-O1`.  No set contains another.
`rules.cpp` has no `x - x`, `x ^ x`, `x & x`, `x | x`, no `neg(neg x)`; the AST files have some of them for
C only.  Harm: C++ and Rust, and everything inlining or unrolling exposes after the walk, get the smallest
set.  This is the VIR side of R24-55 [KNOWN]; the fix is the one that item names (the rules on VIR, the
AST copies deleted), and the table under OPTIMIZATION GAPS lists what `rules.cpp` lacks.

### [low] [CONFIRMED] Loop passes restate "one preheader, one latch, counter from a constant"

`induction-offsets`, `pointer-inductions`, `loop-bases`, `count-down`, `unroll-two`, `unroll-counted` and
`unroll-branches` each describe (per their headers) the same counter recognition: a header parameter that
is a constant from the preheader and `add p, c` from the latch, bounded by `icmp p, N`.  `loop-rounds.h`
(369 lines) holds it for two of them.  This extends `06-vir.md`'s "eight loop finders" from the loop to
the induction variable: there is no shared answer to "what are this loop's inductions and its trip count".
Fix: one `LoopCounter` analysis (start, step, bound, condition, wrap facts) in `loop-rounds.h`, used by all
seven; the vectorizer's `exit_test_read` (`vectorize.cpp:2817`) is the most complete version to start from.

## ARCHITECTURE

### [high] [KNOWN, extended] Promotion gives up on any field read behind a landing pad

`slot-promotion.cpp:417-418`: `stays = in->op == Load && pad_reached[block_of[i]]`, and `pads_reach`
(`:201-220`) marks every block reachable from a landing pad, transitively.  `PLAN-vir-eh.md:32` records
it as "locals of functions with a try stay in memory".  Reading the code shows it is wider than that
sentence: a cleanup pad that runs an inlined destructor reads the object's fields, and a catch handler
that falls through reaches the whole rest of the function, so every local read after the `try` statement
stays in memory, not only those in the handler.  The rule looks stricter than the algorithm needs:
`parameter_possible` (`:611`) already refuses a block parameter at a pad block, which is the real
constraint (an `invoke`'s unwind edge passes no arguments), and a value live into a pad could be stored
to a slot only in front of the invokes that reach it.  [SUSPECTED] that the load rule can simply go;
settle by deleting the `stays` term and running `vtest eh` with `-fvir-verify`.  Smallest fix if it cannot:
limit `pad_reached` to blocks the pad dominates.

### [high] [CONFIRMED] arm64 has no value numbering across blocks; compares are block-local everywhere

`value-numbering.cpp:330-332`: a pure instruction's key gets the block as its generation when it is an
`icmp`/`fcmp`, or when the target is not x86-64 and the instruction is not floating point.  So on arm64
`a + b` computed in a dominating block is computed again in every block that needs it, and the
dominator-scoped table with its undo log serves loads and floats only.  The comment gives the reason for
compares (flags do not survive a block) but none for arm64's integers; I read it as a register-pressure
workaround from the pre-IR.  Harm: redundant address arithmetic, extensions and multiplies across blocks on
the target the kernel build uses.  Fix: remove the target test for operations that are not free in an
addressing mode (keep it for `ptradd` by a constant and for `ext`/`trunc`), measure `.text` and
instructions on the arm64 suites; a compare can be shared when its user is a `select` or a value use
rather than a `brif`.

### [high] [CONFIRMED] C++ gives VIR no alias tags, no pure calls, and nothing reads `restrict`

- Alias tags (SPEC-vir.md 7.2) are set only by the C walker: `lower-memory.cpp:476` and `:572` copy
  `e->access_alias_class`, which `codegen/walk/expression.cpp:1217-1221` computes and forces to 0 for the
  lowered C++ AST (`c->built`).  `gen/function-builder.cpp:906-910` emits every load with operand `b` 0.
  The four passes that consult tags (`load-forwarding.cpp`, `loop-accesses.h:139`, `hoist-loop-loads.cpp`,
  `rotate-loops.cpp`) therefore treat every C++ store through a pointer as writing every load's bytes
  unless it is the same base at another constant offset.  `this->n` is reloaded after every store to
  `this->data[i]`.
- `VirInsnFlagCallPure` and `VirInsnFlagCallConst` (`include/vir/vir.h:347-348`) have no producer in either
  front end and one reader (`inline.cpp:249`).  Value numbering ends the memory generation at every call
  and never numbers a call.  `__attribute__((pure))`, `const` and the library functions clang knows as
  `readonly` (`strlen`, `memcmp`) are opaque calls.
- `rg -i 'restrict|noalias'` over `src/vir/` finds one comment (`alias.h:16`, sret).  A `restrict`
  parameter does not help forwarding, hoisting or the vectorizer, which emits its run-time range checks
  (`vectorize.cpp:1299`, at most 8 pairs) for pointers the source declared disjoint.

Fix, in order of return: tags from sema2's scalar types in `FunctionBuilder::load`/`store` (the class
function at `expression.cpp:1158` is small and front-end neutral in what it decides); the two call flags
set from the declaration's attributes and read by value numbering (a `const` call is a pure instruction, a
`pure` one is keyed by the memory generation like a load); a per-parameter `noalias` bit that
`alias::pointers_distinct` answers.

### [medium] [CONFIRMED] Two inliners with different rules, neither with a call-site view

C functions are inlined by the walker on the AST (`codegen/walk/expression.cpp`, `WalkInlineCall`); C++
and Rust by `vir/inline.cpp` under `build-attempt.cpp:185-192` (`INLINE_COST_MAX 30`, `DECLARED_MAX 80`,
`ONCE_MAX 2000`, `OPTIMIZED_MAX 45`, `OPTIMIZED_DECLARED_MAX 65`, `MEASURED_MAX 1000`, `CALLER_MAX 40000`,
`ROUNDS 64`).  On the VIR side the cost is the callee's instruction count with a call as 5
(`inline.cpp:777`), taken on the front end's unoptimized VIR, with a middle band measured by optimizing a
copy (`06-vir.md` has the compile-time side).  What the decision does not see: constant arguments (a
callee that folds to nothing when a flag is 0 costs its full size), the call site's block being cold or in
a loop, the callee's own callees.  What `shape_of` (`inline.cpp:41`) and `sites_find` (`:486`) refuse
outright: variadic and `noreturn` callees, a callee with a by-memory parameter slot, indirect calls (no
devirtualization precedes it), a callee with landing pads at an `invoke` site (`:524`;
`PLAN-vir-eh.md:31` [KNOWN]), and a recursive callee beyond one copy.  The pad rule matters most: a small
C++ function that constructs a local with a destructor is not inlined into any caller that has a cleanup
of its own.  Fix: finish `PLAN-vir-inline.md` so C uses the VIR inliner too (R24-60), then add the three
call-site terms (constant-argument bonus by counting the callee's branches on parameters, cold-site
penalty from the block flag, loop bonus), and chain the callee's pads to the site's pad.

### [medium] [CONFIRMED] A lowering preference lives in the simplifier and undoes value numbering

`simplify.cpp:312-365` (`address_offsets_fold`) gives every load and store its own `ptradd base, k`
directly in front of it, because the lowerings fold a displacement only from a `ptradd` its single user
follows.  That is the job `address-sink` and `address-clone` have as rows of their own; here it runs
inside each of the eleven `simplify` rows, after numbering merged those same additions.  See PERF for
what that costs.  Fix: the lowerings accept a shared `ptradd` by a constant as a displacement (they
already look through one), and the function and both passes go.

### [medium] [CONFIRMED] No shared notion of "this instruction may be speculated"

`if-conversion.cpp:185-205` has a list of opcodes safe to run on both paths; `hoist-loop-values` has its
`P`/`U` effect test and its own rule for dropping `nsw` (header); `hoist-loop-loads` proves a load runs by
dominance of every exit and latch; `condition-merge` and `thread-branches` each have an instruction limit
and a no-calls test (headers).  Loads are in none of the speculation lists, so `if (c) x = p->f;` with `p`
already dereferenced on the path is never a select (see gaps).  Fix: one
`speculation_cost(f, v, dereferenceable)` in `include/vir/pass.h`, where `dereferenceable` comes from the
table `null-checks.cpp` already builds (a pointer accessed in a dominating block).

## OWNERSHIP

### [medium] [CONFIRMED] Nobody owns "the address of a field" across passes

A constant-offset address is canonicalized four ways by four owners: `ptradd_simplify`
(`rules.cpp:1531`) merges chains, value numbering shares them, `address_offsets_fold` unshares them,
`hoist_same_root` (`loop-accesses.h:87-93`) then has to recognize "one addition made twice" because the
unsharing happened, and `hoist_address`/`pointer_root` (`null-checks.cpp:39`)/`far` keys in
`load-forwarding.cpp` each walk the chain again to recover (root, offset).  Fix with the ARCHITECTURE item
above: one helper `address_root(f, v) -> {root, offset}` in `alias.h` and no pass that splits.

### [low] [CONFIRMED] The builder's undefined value is the constant 0

`lower-memory.cpp:1201-1209` with `variables.cpp:161` (`virbuild_undefined_value`): a local declared
without an initializer is written 0 at its declaration so that a promoted value is not carried round a
loop.  It is correct and cheap in most cases, but the zero is a real store until `dead-stores` or
`promote` proves it unread, and a zero survives as a block-parameter argument at joins where one arm never
assigns.  VIR has no `undef`; SPEC decides that.  No fix proposed, noted because it is a shape later
passes pay for.

## PERF (compile time)

### [medium] [SUSPECTED] Every `simplify` row reports a change for a block with two accesses of one field

`simplify.cpp:312-365` against `:964-975`.  Row n: numbering forwards the second `ptradd base, k` of a
block to the first (`forward[v] != v`, a change), then `address_offsets_fold` sees a `ptradd` with two
users and appends a fresh copy for each access (`f->insns[q].a = n`, so `memcmp` against `original`
differs).  Row n+1 starts from the split form and does the same again.  `x->n++` (a load and a store of
one field) is enough.  Consequences: `changes_count` is never 0, so the row commits (editor, canon,
dominators), every `IfPreviousChanged` row behind it runs, and `-fvir-passes=time`'s "changed" column
overstates.  I read both functions but did not run it; `bench/vir-passes.py` showing "changed" on the
last `simplify` rows for a function that is at its fixed point settles it.  Fix: do not count a row whose
only changes are an address copy replaced by an equal one, or remove the function (ARCHITECTURE).

### [medium] [CONFIRMED] Slot promotion: restart of all fields, and a dominator-chain walk per read

- `slot-promotion.cpp:1271-1285`: parameters are placed field by field; when one field fails
  (`parameter_possible`, an address-taken block or a pad) the loop sets `again = true`, breaks and starts
  every field from the first, although the marks are per field and `*np = start` has already rolled the
  failed one back.  A function with computed `goto` and F fields that each fail costs F² placements, each
  a walk of the frontier.
- `:760-788` (`value_at_end`, `value_at_entry`) with `parameter_of` (`:750`): the value a load reads is
  found by walking the immediate-dominator chain from the load's block and scanning the `ends` list and
  the block's parameters linearly at each step, although the rebuild already visits blocks in dominator
  preorder and could keep a stack per field.  Cost: loads × dominator depth × entries per block; a long
  `if`/`else if` chain or a big `switch` body with a few hot locals makes it quadratic.
- `:1141` (`debug_variables_find`) loops over every block for every debug record.

Fix: fail a field without restarting the others; the standard rename stack (push on store, pop on leaving
the dominator subtree); one pass over the blocks for the debug records.

### [low] [CONFIRMED] Far load forwarding scans writers per load

`load-forwarding.cpp`: each candidate load checks the writers between the dominating access and itself by
position, bounded by `FAR_LOAD_WRITERS_MAX 32` and a path set of at most 64 blocks.  The bounds keep it
linear in practice; they also mean a load behind a 33rd unrelated store is silently not forwarded.  No
fix needed for time; see gaps for the precision side.

### [low] [CONFIRMED] One-candidate-per-round passes rebuild dominators each round

`loop-carried-loads.cpp:187-203`: up to `CARRY_LOADS_MAX` rounds, each building dominators, the loop
table (`hoist_values_home`) and scanning all headers to find one load, then an edit and canon.
`hoist-loop-loads.cpp:137-150` does the same per `budget` round, `rotate-loops` and `unroll` per loop
(headers).  This is `06-vir.md`'s "analyses rebuilt" table seen from the passes; the fix is the same
(analyses cached on the function with an invalidation bit) plus collecting all candidates of disjoint
loops in one round, as `unroll-two` already does.

## MEMORY

### [low] [CONFIRMED] `calloc` of a word per instruction in passes

`null-checks.cpp:104-107` (two arrays per run) and `simplify.cpp:512` (`slot_strings_compute`, a word per
instruction) allocate from the heap on every run where other passes use `f->scratch` or the context's
block arrays.  Small, but they are the passes that run on every function at `-O1`.  Fix: `f->scratch`
(null-checks needs one word per value and one per block, which is what `dead-params` already does with
it).

Nothing else new: the simplifier's and promotion's reservations are `06-vir.md`'s.

## OPTIMIZATION GAPS

What exists, in which shape, and what is missing.  "Header" in the last column means the statement is from
the pass's header comment, not its body.

| Optimization | State | Where, and the shape it takes |
|---|---|---|
| Constant propagation (SCCP) | missing | Folding is per instruction (`rules.cpp:1808` `integer_fold`); a constant passes a join only when `parameters_trivial_remove` sees equal arguments after a branch folded, repeated up to `budget` rounds (`simplify.cpp:1126`).  No lattice, no optimistic treatment of loops: a parameter that is 0 from the preheader and itself from the latch is found, `x = 0; while (..) x = x * 1;` only by the rules happening to fold first |
| Facts from branches | narrow | `dominating_comparison` (`rules.cpp:770`): range of `x` from up to 16 dominating single-predecessor `brif (icmp x, K)`, K constant; `dominating_same_comparison` (`:826`); `tested-values` (`x == 5` makes x 5, not read); `null-checks.cpp` (accessed means non-null).  No ranges through arithmetic, none from `x < y` with y not constant |
| GVN, pure expressions | narrow | Dominator-scoped hashing on x86-64; block-local on arm64 and for all compares (`value-numbering.cpp:330`).  The key includes the flags, so `add nsw a, b` and `add a, b` are two values (`:321`).  Not commutative-aware beyond constants to the right (`rules.cpp:2228` lists the commutative ops; operands are ordered there) |
| GVN of loads | narrow | A load is the earlier load or store of the same address value in the same memory generation (`value-numbering.cpp:245`, `:749`), a generation ending at every call, store through an unknown pointer and join.  Across blocks: only from a dominating access, by (base, constant offset), `load-forwarding.cpp` |
| PRE (partial redundancy) | missing | A load available on one of two predecessors is not made available on the other; `load-forwarding.cpp`'s header says memory state ends at every join.  No expression PRE either |
| LICM of pure values | exists | `hoist-loop-values.cpp` (header): pure, operands invariant, `nsw` dropped unless it runs every round, divisions stay, with a register-pressure count |
| LICM of loads | narrow | `hoist-loop-loads.cpp:71-99`: scalar, address = constant offsets from a value outside, block dominates every latch and exit, no call/atomic/asm/memcpy/memset anywhere in the loop (`loop-accesses.h:96-115`), at most `HOIST_WRITERS_MAX` stores, each proved disjoint by same-root offsets or tags.  One call in the loop stops every load; a load under a condition never moves |
| LICM of stores (scalar promotion of memory) | narrow | `loop-carried-loads.cpp`: a load/store pair at one invariant address becomes a header parameter, the store stays each round.  No store is sunk to the exits, so `for (..) *sum += a[i]` still stores every round |
| SROA | exists, with holes | `slot-promotion.cpp`: per-field pruned SSA.  Takes scalar fields, mixed-width integer fields within 8 bytes, 16-byte vectors by lanes, zero `memset` over whole fields.  Leaves: escaping slots (any `memcpy` not rewritten by `slot-copies`/`aggregate-copy`, any variable index, any call argument: `alias.cpp:87-116`), pinned and volatile, overlapping accesses beyond 8 bytes, a float inside a mixed field, a load needing two conversions, more than `PROMOTE_FIELDS` fields, a field loaded behind a pad (`:417`), a field needing a parameter at an address-taken block (`:615`) |
| memcpy/memset forwarding and elision | narrow | `slot-copies` (register-sized and field-wise copies become loads and stores), `aggregate-copy` (copy onto itself, a temporary retargeted, sret copy-out, zeroed record of at most 4 fields; straight-line block chains only), `memcpy_call_fold` (`simplify.cpp:698`, constant source up to 128 bytes), `slot-forwarding` (zero fill up to 64 bytes).  Headers for the first three.  Missing: `memcpy(a, b); memcpy(c, a)` to `memcpy(c, b)` in general, a load from memcpy'd memory outside slots, memset then store-all elision, `memcpy` of a non-slot global |
| DSE | narrow | Slots: `dead-stores` (whole function, flow-insensitive), `unread-stores` (backward liveness, non-escaping slots up to 64 bytes).  Memory through pointers: `overwritten-stores`, within one block only; `store_is_of_loaded` (`value-numbering.cpp`).  No cross-block DSE for non-slot memory, none for escaping slots after their last escape use |
| Jump threading | narrow | `thread-branches` (same condition as a dominating branch, copies at most `THREAD_INSNS_MAX`, no calls, no loop headers), `condition-merge` (a constant argument into a block that only tests its parameter), `repeated_branches_fold` (`simplify.cpp:915`).  No threading on a known range or through a `select`/`switch` |
| Tail merging / cross jumping | missing | `rg` over `vir/pass`, `arch/*/vir`, `codegen/rec` finds none.  `join-blocks` only joins a block with its single successor.  Identical return sequences and cleanup tails are emitted once per path |
| CFG simplification | exists, spread | canon (unreachable blocks), `join-blocks`, `constant_branches_fold` (`simplify.cpp:1028`), `negated_branches_swap` (`:888`), `trivial-parameters`, `condition-merge`, `if-conversion`.  No single place; an empty block with parameters is removed only by the pass that happens to see it |
| If-conversion | narrow | `if-conversion.cpp:185-205`: arms of at most 2 non-`trunc` instructions from a fixed list (no load, division, store, float op), at most 8 selects, values up to 16 bytes.  No conditional store as select of the stored value, no `min`/`max`/`abs` forms beyond what the two-instruction limit admits.  arm64 refuses when every select keeps or replaces a parameter (`:415`) |
| Switch lowering | narrow | C: table, bit set, tree or chain chosen on the AST (`codegen/opt/switch.cpp`, `lower-value.cpp:639-723`).  C++: one `Switch` with all arms (`statements.cpp:520`, `function-builder.cpp:1464`), which x86-64 lowers as a dense table or a linear compare chain (`arch/x64/vir/switch.cpp:47`, `:84-118`); arm64 the same.  Confirms `07-backends.md`'s suspected item for C++: no tree, no bit test, no split of a sparse switch into dense clusters.  `switch-values` turns a value-selecting switch into arithmetic but builds no lookup table in memory (header) |
| Loop unswitching | missing | `rg -i unswitch` finds nothing; an invariant `if` in a loop is tested every round |
| Loop rotation | exists | `rotate-loops` (header): header of at most `ROTATE_INSNS_MAX` without stores or calls, up to `ROTATE_LOOPS_MAX` loops |
| IV strength reduction and elimination | narrow | `induction-offsets`, `pointer-inductions`, `loop-bases`, `count-down`, `step-compare` (headers): one counter, constant step 1..2^20, single preheader and latch, innermost.  No general recurrence analysis (no SCEV): a second induction `j += 3` beside `i++` is not related to it, no linear function test replacement beyond the listed compare forms, no exit value except `delete-loops`' `s += 3` case |
| Loop idiom recognition | missing | No pass turns a zeroing or copying loop into `memset`/`memcpy` (the hits for `memset` in `vir/pass` are slot and vector passes).  The vectorizer takes such loops 16 bytes at a time instead, with its run-time checks and scalar remainder |
| Unrolling, full | exists | `unroll` (straight line, constant count, early exits), `unroll-branches` (branches and calls inside, constant counter bound) (headers) |
| Unrolling with remainder | narrow | `unroll-counted` (header): one-block loops of at most 14 instructions, factor 2/4/8, remainder run by the original loop.  `unroll-two`: vector loops of even constant count only.  No unrolling of a multi-block loop with a run-time count |
| SLP | narrow | `float-pairs` (two float stores in a block), `loop-pairs` (two float header parameters; x86-64 only), `pair-loads`/`pair-stores`/`wide-stores` (not read).  No general pack of four or eight scalar operations, no integer SLP |
| Loop vectorizer | narrow | See the notes below the table |
| Inlining | narrow | See ARCHITECTURE |
| Dead argument / return elimination | missing | `dead-params` removes block parameters, not function parameters |
| Constant argument propagation | missing | [KNOWN] TODO.md "IPA constant propagation" |
| Attribute inference (pure, const, noreturn, nounwind) | missing | Nothing infers them; the flags have no producer (ARCHITECTURE).  `nounwind` [KNOWN] `PLAN-vir-eh.md:34` |
| Tail calls | exists | `tail-recursion` (self calls; ignores `-fno-optimize-sibling-calls`, R24-5 [KNOWN]); sibling calls decided at lowering (`lowering-driver.cpp:365-659`, not read) |
| Devirtualization | missing | `sites_find` takes direct `Symaddr` callees only (`inline.cpp:486`); no pass turns a load from a known vtable into a direct call.  Value numbering could already forward the vptr store to the load in a constructor's caller; nothing then folds a load from a constant vtable symbol unless `literal_load_value` (`simplify.cpp:653`) covers relocated pointers (not checked) |
| Alias analysis | narrow | Escape analysis of slots (flow-insensitive, `alias.cpp`), same-base disjoint constant offsets, two distinct globals, fresh `malloc` results (`load-forwarding.cpp:68`), tags for C only.  No `restrict`, no points-to, no "slot does not escape before this call" |
| Known bits / ranges | narrow | Used by `rules.cpp` for masks, shifts and compares (`mask_simplify :1435`, `field_overwritten :1405`, sign-bit tests).  No value-range analysis; `06-vir.md` has the four separate analyses |
| Division by constants | exists | `constant-division` (header): magic multiply for sdiv/udiv/srem/urem, exact division by inverse.  `rules.cpp:1965` udiv/urem by 2^k; the i32 divisor 0x80000000 is missed there because the constant reads back negative (`:1966`), and `constant-division` then takes it |
| Strength reduction (scalar) | narrow | `mul nsw` by 2^k to `shl` in the builders only; whether an unsigned or wrapping multiply by 2^k becomes a shift is left to the lowerings (not checked).  `factor-sums` (header) for `x0*K + x1*K` |
| Reassociation | narrow | `add_chain_simplify` (`rules.cpp:1615`) and `bitwise_chain_simplify` (`:1657`) fold constants along a chain; `mul_add_distribute` (`:1717`); `factor-sums`.  No ranking of operands, so `(a + b) + c` and `(a + c) + b` are different values to numbering |
| Peepholes (instcombine) | narrow | See notes |
| FP rules | minimal | Constant folds of `fadd/fsub/fmul/fdiv` that skip NaN results and `fenv` functions (`rules.cpp:282`), `fneg`, conversions.  Nothing else, which is correct under strict semantics for most identities, but the always-valid ones are missing too (notes) |

Notes.

**Peepholes: what `rules.cpp` has and lacks.**  About thirty rule families: integer and float constant
folding; `ext`/`trunc` chains and loads that take the extension; twelve compare rules (constants to the
right, `x == x`, booleans against 0/1, negation, `x + 1 > y` under `nsw`, exact quotients, widened
products, sign and zero extensions, unsigned against 0 and the maximum, `x + c == k`, dominating
compares); shifts (two shifts merged, field reads, shifted-out bits); `ptradd` and pointer difference;
add and bitwise chains with constants; `x - (x + j)`; distribution of a constant multiply; unsigned
division by powers of two and dividend below divisor; `i2p`/`p2i` round trips; stores of extended or
masked values; `c ? 1 : 0`; `u2f` to `s2f`; identities with 0, 1 and all-ones; vector lanes.  All
rewrites read were sound, including the `nsw`/`nuw` bookkeeping in `add_chain_simplify`.

Absent, each [CONFIRMED] by reading the dispatch (`rules.cpp:1808-2233`) unless noted:
- same-operand identities: `x - x`, `x ^ x` (0), `x & x`, `x | x` (x).  Inlining and unrolling produce
  them; the C walker's AST rules never see those.
- `neg(neg x)`, `not(not x)`, `a + neg(b)` to `a - b`, `0 - x` to `neg`.
- `select`: constant condition, equal arms, `select(c, x, y)` with `c` known from a dominating branch,
  select of selects on one condition.  Only `c ? 1 : 0` (`:2060`) and the x86-only `order_simplify`.
  If-conversion makes selects late in the pipeline, so a branch that folds afterwards leaves them.
- `fcmp` of two constants, and of `x` with itself for the ordered-equal case that is `x == x`.
- compares: `x - y == 0` to `x == y`, `(x & m) == 0` against known bits, `(x ^ y) == 0`, signed
  compare to unsigned when both are known non-negative.
- narrowing: `trunc(add(ext a, ext b))` to `add a, b`, and the same for `and/or/xor/mul/shl`.  The C
  builder widens through i64 freely (below), so this is the rule its output wants most; `demanded-bytes`
  and `redundant-extensions` (not read) may cover part.
- de Morgan and absorption (`a & (a | b)`), `(a & b) | (a & c)`.
- two logical shifts whose counts sum to the width or more (`:1514` returns without folding to 0).
- the always-valid float rules: `fneg(fneg x)`, `x * 1.0`, `x / 1.0`, `x - 0.0`, `x + -0.0`,
  `x / 2^k` to `x * 2^-k` (exact), `fabs(fabs x)`, `fabs(fneg x)`.  [SUSPECTED] for the last two: `fabs`
  handling was not looked for outside `rules.cpp`.
- sdiv by a power of two is `constant-division`'s and the builders'; not a gap.

**Vectorizer limits** (`vectorize.cpp`, legality and cost parts read):
- vector width: 128 bits only, `vf = 16 / element size`, body unrolled twice; AVX2/AVX-512 targets get
  the same loop.  One lane width per loop, chosen from the first store (`lanes_choose :2672`), so a loop
  that reads `uint8_t` and writes `uint32_t` works only through the special widening case.
- shape: innermost, one exit test `icmp(linear, invariant)` in the header, body a chain of blocks.  A
  conditional is accepted only if if-conversion already made it a select (so only two-instruction arms:
  no conditional store, no conditional load).  No masking, no tail folding: the remainder is the scalar
  loop.  No early exit (`if (a[i] == k) break`), no outer-loop or nested vectorization, no interleaved
  groups (`a[2*i]`, `a[2*i+1]` together).
- reductions: integer add and sub as lane sums (`:2742`), at most 8.  Float sums and select-extrema are
  kept in scalar order (lanes extracted one by one), so a float dot product gains only the multiplies;
  there is no `-ffast-math`/`reassoc` path.  No `mul`, `and`, `or`, `xor`, `min`, `max` reductions; a
  separate packed byte-OR (`:3903`).  arm64 refuses a loop whose only gain is an ordered reduction
  (`:3813`).
- memory: stores need a constant stride that is a multiple of the element and at most 2^20; at most 64
  accesses, 64 invariant loads, 32 inductions, 40 header parameters; at most 8 run-time range-check pairs
  (`:1299`), no use of `restrict` or tags to drop a check.  Non-unit strides and indexed reads are
  assembled lane by lane under one cost test (`strided_lanes_pay :3720`); no gather on AVX2.
- no calls of any kind in the loop, so `sqrtf`, `fabsf`, `fminf` stop it unless `math-calls` ran first
  (it does: the row is early).
- cost model: a handful of counted conditions, not instruction costs per target.
- trip count and dependence logic (`dependences_check :1373`, `exit_test_read :2817`,
  `preheader_build :2918`, `vector_count_make :3005`) were checked for i32 sign/zero extension, 64-bit
  wrap, `!=` tests with a power-of-two step and counting to zero: no fault found; an undercount is safe
  because the scalar loop tests again.  R24-73 [KNOWN] lists the loops it leaves scalar.

**What the builders emit that passes must clean up.**
- C (`codegen/vir/`): the walker's "registers" are variables with one value per block; a read in a block
  that did not write the register is a load from a private slot and the predecessors store into it after
  the walk (`variables.cpp:1-3`).  Every eligible scalar local is a private slot too
  (`lower-memory.cpp:1077-1199`, `:1164`).  So before `promote` all values that cross a block go through
  memory.  At `-O1` and up `promote` rebuilds them; at `-O0` only `slot-forwarding` runs (required row).
  Consequence of the pad rule above: in a function with landing pads even expression temporaries that
  cross a block behind a pad stay in memory.
- narrow locals are normalized on every write: `ext` to i32 with the local's signedness
  (`lower-memory.cpp:533-543`), and narrow loads are made as i64 when signed (`:453-459`), so
  `signed char c = a + b; return c;` is `ext.1s`, then conversions to and from i64.  `redundant-extensions`
  and `ext_simplify` exist for this.
- C++ (`gen/function-builder.cpp:900-910`): every `int`-sized load is a `load` of type i64 with the
  extension, then `trunc`, "the form the walker gives the simplifier"; bit-field loads are byte pieces
  or-ed and shifted (`:871-900`).
- compares are i32 0/1 values (`lower-value.cpp:556-583`); `virbuild_brz` (`:621-637`) branches on the
  value itself, so `if (a < b)` is `brif (icmp)` directly when the walker calls `cmpbr`, but
  `if (x)` on a compare stored in a register is `brif v` with v the compare: no `icmp ne (icmp), 0` layer
  is added here.  Whether sema2's condition lowering adds one was not checked.
- pointer subtraction by a variable is `ptradd p, neg(y)` (`lower-value.cpp:332-345`); with no
  `a + neg(b)` rule the `neg` stays an instruction on x86-64 unless the lowering folds it.
- contraction to `fma` is decided in the builder from "the register still holds the product this
  expression made" (`lower-value.cpp:3220-3290`), arm64 only (`:3230`); R24-71 [KNOWN].  It cannot see a
  product through a local or an inlined call; a VIR pass after promotion would.
- aggregate copies: 1/2/4/8 bytes and 16 bytes with a slot on one side are loads and stores, vectors are
  one value on x86-64 only, the rest `memcpy` (`lower-memory.cpp:932-1043`).  A 12- or 24-byte record
  copy is a `memcpy` that keeps both slots in memory unless `slot-copies` or `aggregate-copy` rewrites it.

## BUGS

### [medium] [SUSPECTED] if-conversion: `hoist_point` does not check a select's third operand

`if-conversion.cpp:313-322`.  When the condition is the last of a chain of `and`/`or` of compares that
ends the block, the arms are hoisted in front of the first member `v` instead of in front of the branch.
The loop that refuses this when an arm reads a member tests `resolve(insns[q].a)` and `.b` only.  A
`select` in an arm has its false value in `.c`.  `arm_is_hoistable` (`:206-209`) does check `.c`, but only
against `cond` itself, not against the other members.  An arm holding `select(z, w, c1)`, where `c1` is a
member compare of the chain (possible after an inner round made the select and `arm_values_reuse` (`:124`)
replaced the arm's own compare by the block's equal one), is then copied in front of `c1`: a use before
its definition.  The verifier would report it under `-fvir-verify`; without it the lowering reads a
register not yet written.  Settle: `-O2 -fvir-verify` on

    int f(int a, int b, int d, int e, int z, int w, int r) {
        if ((a < b) & (d < e)) r = z ? w : (a < b);
        return r;
    }

and variants with `|` and three members.  Fix: test `.c` in the loop at `:317-320` (one line), and in
`arm_is_hoistable` test all three operands against every member rather than `cond`.

### [low] [CONFIRMED] null-checks: the two offsets are bounded separately, their sum is not

`null-checks.cpp:39-62` and `:124-127`.  `pointer_root` strips constant offsets up to one page from the
accessed address and, separately, from the checked pointer, and both map to the same root.  A check of
`root + j` after an access of `root + k` is folded to "not null" when |j| and |k| are each below 4096.
If `root + j` is 0 the access was at `k - j`, up to 8190 or down to -8190: the argument in the header
("nothing is mapped at the first and last pages") covers one page, not two.  Harmless where
`mmap_min_addr` is 64 KiB (Linux default) and on Darwin's 4 GiB page zero; wrong on a system configured
with `mmap_min_addr` 4096, and the kernel build has the option off.  Fix: store the access's offset next
to its block and require `|k - j| < NULL_PAGE`.

### [low] [CONFIRMED] Missed, not wrong: i32 `udiv x, 0x80000000`

`rules.cpp:1965-1967`: the constant reads back sign-extended, so `k > 0 && has_single_bit` fails and the
shift is not made; `constant-division` handles the divisor later with a multiply sequence where one
shift would do.  Fix: mask `k` to the type's width before the test.

### Known, one line each

- R24-82: `sdiv INT_MIN, -1` folded or kept against the `idiv` trap.
- R24-5: `tail-recursion` ignores `-fno-optimize-sibling-calls`.
- R24-101: `FENV_ACCESS` ignored in C++ (the simplifier's float folds test `VirFunctionFlagFenv`, which
  only C sets).
- R24-10: delete-loops superlinear.  R24-14: stale level comments in the pass table.

### Read as a sceptic and found sound

So the owner knows what was checked rather than assumed:

- `integer_fold` (`rules.cpp:1808`): shift counts masked to the width, divisions by zero and
  `INT_MIN / -1` left as instructions.
- float folds (`:282`): no fold when the result is NaN or the function has `fenv`; `f2s`/`f2u` only when
  the truncated value is in range (`:400`).
- `nsw`/`nuw` in `add_chain_simplify` (`:1615`), `compare_without_step` (`:1119`, needs `nsw`),
  `sign_extended_compare` (`:1021`).
- in-place rewrites of instructions already in the value table (`mul_add_distribute`, load retyping) are
  guarded by `entry_holds` (`value-numbering.cpp:414`).
- load forwarding across calls and stores: memory generation ends at a call, at a store through a
  non-slot pointer, and at a join; non-escaping slots have their own generation; a variable-index store
  into a slot makes the slot escaping (`alias.cpp:87-116`), so it cannot slip past `slot_generation`.
  Volatile and pinned accesses are never keyed.
- slot promotion: escaping, pinned and volatile slots are refused before any field is built; the
  mixed-width merge and extract arithmetic (`slot-promotion.cpp`, the `field_value_*` functions) is right
  for both signs and for a store narrower than a later load.
- if-conversion speculates no load, division or store and drops `nsw`/`nuw`/`exact` on what it copies
  (`:329`).
- `hoist-loop-loads`: a load moves only from a block that dominates every latch, exit and `ret` of the
  loop, and only from the header when the loop has an inner cycle that may not end (`:77-80`); volatile
  loads never.
- `loop-carried-loads`: refuses loops with an inner cycle, with other writers that may alias, and with a
  non-`br` entry; the initial load is placed in the block before the loop only for loops whose every
  round runs the load's block.
- the vectorizer's trip count and dependence tests, as listed in the notes above.

## What to do first

1. Alias tags and `pure`/`const` call flags from the C++ builder (ARCHITECTURE): small, and four passes
   start working on C++.
2. The pad rule in slot promotion: try removing the load condition; otherwise restrict it to blocks a pad
   dominates.
3. Value numbering across blocks on arm64, measured.
4. The missing peepholes on VIR (same-operand identities, select folds, narrowing, the exact float
   rules), which also retires `codegen/opt/` for C.
5. A sparse-switch split on VIR (tree of dense clusters and bit tests) so C and C++ share one strategy.
6. The if-conversion `.c` check and the null-checks offset bound: two one-line fixes with a shape test
   each.
7. Then the general forms, in the order real code needs them: loads at joins (PRE of loads), store
   sinking out of loops, loop unswitching, memset/memcpy idioms, SCCP.
