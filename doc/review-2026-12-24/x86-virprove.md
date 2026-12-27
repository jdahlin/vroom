# Track X86-BACKEND and VIRPROVE — review of 2026-12-24 (46 commits)

Read-only review; nothing was built or run. Paths are relative to the worktree
`/source/vroom/.claude/worktrees/review-2026-12-24` (origin/main c08a8e4ac0). Line numbers are of that tree.
"CONFIRMED" = confirmed by reading the code and its callers, not by running it.

## Findings

### DUPLICATION

**XB-1 (medium) arm64 kept the quadratic per-parameter signature walk that x86-64 just got rid of**
Commit 8d3f605671. `src/arch/x64/vir/calling-convention.cpp` (class `X64Arguments`, `x64_vir_parameters_place`) vs
`src/arch/a64/vir/calling-convention.cpp:331-343`, `src/arch/a64/vir/calls.cpp:186-200`,
`src/arch/a64/vir/lowering-internal.h:16` (`A64_VIR_OPERAND_MAX` 512).
x86-64 now places all groups of a signature in one pass; arm64 still calls `a64::vir_parameter_word` +
`a64_vir_arguments_assign` once per `Param` (walks the signature from the start each time) and refuses more than 512
words. The stress test `parameters-30k` (`src/bin/vtest/suite-stress.cpp`) is pinned to `--target=x86_64-linux-gnu`, so
nothing shows the arm64 side. Harm: same decision ("where is group g") implemented twice with different complexity and
different limits; a generated signature that x86-64 compiles is a refusal on arm64. Fix: lift the one-pass
"positions of every group" shape into the shared driver (a per-target `assign(group) -> position` callback, table held
in the lowering context) and drop the 512 limit. CONFIRMED.

**XB-2 (medium) "x op identity" for vector and/or exists in the simplifier and again in x86-operators**
Commits 5a8e1eef1d / d3877642f5 (file grew through the day). `src/arch/x64/vir/operators.cpp:474` (`all_ones_and`),
`:499` (`zeros_joined`), `:506` (`shift_by_zero`) vs `src/vir/pass/simplify/lanes.cpp:193-216,331-340`, which already
folds And/Or with all-ones/zero for the vector `Op::And` and for x86 `pand`/`por` (codes given by the host).
Harm: the same identity kept at two levels; a fix to one (e.g. which constants count as "all ones") does not reach the
other. Fix: delete the two x86-operators rules, or if the simplifier misses a shape after `x86-operators` ran, re-run
the lanes rules there rather than re-implementing them. CONFIRMED that both exist; SUSPECTED that the x86 copies are
now unreachable (settle: count their `changes` with `-fvir-passes=time` on Skia/Highway).

**XB-3 (medium) min/max is recognised in three places, each with its own matcher**
Commits b7e392670d, d3877642f5, 5a8e1eef1d. `src/vir/pass/float-extremes.cpp` (scalar select(fcmp) -> Fmin/Fmax,
x86-64 row only), `src/arch/x64/vir/operators.cpp` `float_minmax_combine` (vector blend-by-compare -> minps/maxps) and
`lane_minmax_combine` (integer lanes -> pmin/pmax). All three match "select/blend whose mask is a compare of the same
two operands" and each re-derives operand order and which compare codes qualify (NaN / signed-zero order for floats).
Harm: three statements of the operand-order rule (`a < b ? a : b`, SPEC-vir 114); the scalar one is in shared `vir/`
but gated to x86, the vector ones only know mnemonics. Fix: one matcher (`compare_selects(f, mask, a, b) -> {min,max,
none, swapped}`) used by all three; make Fmin/Fmax cover the vector types the spec row already lists and lower them,
instead of emitting `Op::X86 minps`. CONFIRMED.

**XB-4 (medium) Commutativity is stated twice with different sets**
Commit c4f1fec570. `src/arch/x64/vir/calling-convention.cpp:214` (`x64_vir_operands_commute`: Mul/And/Or/Xor/Fadd/Fmul,
vector Add/Umulhi, X86 by mnemonic list) vs `src/vir/pass/simplify/rules.cpp:1954` (`opcode_is_commutative`: Add, Mul,
And, Or, Xor, Umulhi, Smulhi, Fadd, Fmul); arm64 got only the Bitcast-in-place half of that commit.
Harm: "which operand dies" is a target-independent allocator hint decided in the x86 directory; the two lists already
disagree (scalar Add, Smulhi). Fix: one `vir::opcode_commutes(op,type)` in `vir/` (opcode-table bit), target adds only
its `Op::X86` codes; let the allocator's fixed-register query use it for both targets. CONFIRMED.

**XB-5 (medium) `constant_words` copied verbatim into both C++ back ends, and redundant with `vconst`**
Commits b8589d9b33 / 03721f5bb4. `src/frontend/cplusplus/emit/definitions.cpp:459` and
`src/frontend/cplusplus/sema2/lower/back-end.cpp:157`: identical linear-dedupe pool of `.L__vector.N` symbols
(64-aligned), used only by `src/arch/x64/codegen/lane-shuffles.cpp:194`. The same day's 93f0468cb8 added `Vconst` +
the lowering's `.LCPV` pool, which does this job (03721f5bb4 itself builds pshufb tables with `insert_lane` of
constants rather than the pool — a third way). Harm: two copies plus two mechanisms for a vector constant; the
front-end pool is quadratic in distinct tables and bypasses `vector-constants`/load-sink. Fix: have lane-shuffles emit
`vconst` and delete both `constant_words`. CONFIRMED (copies identical by reading; not diffed mechanically).

**XB-6 (low) The x86 "mixed builtin" call path is written twice for C++**
Commit 887cedc9f7. `src/frontend/cplusplus/vir-build/x86-builtins.cpp:142-182` and
`src/frontend/cplusplus/sema2/lower/x86-builtins.cpp:250-290` (`mixed_call`), near-identical; the C walker's version is
`src/codegen/vir/lower-value.cpp:2321-2372`. Fix: one function in `codegen/gen` over `FunctionBuilder` values (as
a361d40edb did for `shift_words` — that commit is the model). CONFIRMED.

**XB-7 (medium) Prologue-at-a-marker ("late frame") is decided once per target, by different means**
Commit 5ca0dd90a1 (+ dc42d85e90, cd5a8205f3). Shared and good: the block order (`virbuild_save_point_order`,
`src/codegen/vir/lowering-driver.cpp`). Not shared: arm64 decides in `src/arch/a64/codegen/func.cpp:632-650`
(`a64_function_is_frameless`, `A64NopPrologue`), x86-64 in `src/arch/x64/vir/function.cpp` (gate `spframe &&
shrink_wrap && ...`) and again in the printer (XB-9). arm64 turns it off when `cfi && !Darwin`, x86-64 emits CFI for
it. Harm: the same optimisation has two condition lists; arm64 Linux with unwind tables (the default for C++) never
shrink-wraps (TODO.md:274 R24-74 names arm64 shrink-wrapping as unmeasured — KNOWN in part). Fix: one predicate
"function may place its frame at the save point" in the shared driver with per-target vetoes as data. CONFIRMED.

### ARCHITECTURE

**XB-8 (high) x86 operators are identified by mnemonic strings, and their properties are string lists in five files**
Commits 887cedc9f7, 07aba3771b, 1e0cb90488, 93f0468cb8, d3877642f5, 5a8e1eef1d, c4f1fec570, 03721f5bb4.
Table `src/arch/x64/codegen/simd.cpp:923-959` (`x64_x86_operators[]`), lookup `:993` (linear `strcmp`);
property lists: `src/arch/x64/vir/folds.cpp:268` (`x64_vir_vector_commutes`, 48 strings), `:288`
(`x64_vir_vector_broadcasts`), `src/arch/x64/vir/operators.cpp:210-213,256-266`, `simd.cpp:966`,
`calling-convention.cpp:214`; users in `lane-operations.cpp` / `lane-shuffles.cpp` name instructions as string
literals. Harm: adding an operator means touching the table and remembering each list (commutes? takes a memory
operand? broadcasts? shift? minmax pair?); a missing entry is silent (XB-17). The opcode table of VIR proper keeps such
facts in one row per opcode. Fix: one row per x86 operator `{mnemonic, flags: Commutes|Memory|Broadcast|Shift|...,
min/max partner}` generated as an enum, callers use the enumerator. CONFIRMED.

**XB-9 (high) The printer re-derives whether the late frame is valid, partly by grepping register names in text**
Commit 5ca0dd90a1. `src/arch/x64/codegen/print.cpp:883-921` (`x64_frame_is_made_later`), used at `:1113`.
After the lowering chose a save point, the printer walks the records before the prologue marker and decides again
whether any touches Rbx/Rbp/Rsp/R12-R15 — through record effects, and for raw-text records with
`text.contains("%rbx")`-style tests. Harm: the invariant "nothing before the frame reads a spill slot or a callee-saved
register" has no single owner: the lowering (function.cpp), the allocator's save set (`x64_allocated_registers_save`,
lower.cpp, dc42d85e90), `frame_free` (frame.cpp) and the printer each hold a piece, and the same day needed
cd5a8205f3 to patch their interaction ("a function that saves a register has a frame"). A sub-register spelling
(`%ebx`, `%r12d`, `%bl`) in a text record is not matched by the name list — SUSPECTED hole (settle: read which text
records can precede the marker; inline asm is excluded via `x64_vir_function_has_no_asm`, so it may be unreachable
today). A printer veto also means the shared block order was already changed for a frame that is then made at entry.
Fix: compute the answer once after the records are final (one function over record effects, text records carrying an
explicit clobber mask), store it in the lowering context, and let the printer only read it. CONFIRMED (structure).

**XB-10 (high) 17 of 106 pass rows run for x86-64 only; several are target-independent and produce opcodes arm64 cannot lower**
Commits b7e392670d, 8fa4fc7082, 93f0468cb8, ea909f0954, f3356080eb and the row additions through the day.
`src/codegen/vir/pass-table.cpp` (`VirbuildPassFlagTargetX64` rows: address-sink, vector-constants(-again),
x86-vector-elements(-below-o2), lane-moves(-late/-joined), x86-operators, lane-division, row-offsets, wide-stores,
address-sink-late, float-extremes, load-sink, rotate-form, wide-products). `Fmin/Fmax`, `Vconst`, `X86`, `X86Dot`,
`X86Gather` are in the shared `vir.h` opcode table marked "x86-64:" and have no case in `src/arch/a64/vir/`.
Harm: the "same cut" is drifting — target-independent decisions (min/max idiom, a load next to its one reader,
constants as pool operands, rotate form, 128-bit products) live in shared `vir/pass` but are x86-only by a row flag,
so arm64 gets neither the optimisation (fmin/fmax = one `fminnm`-shaped select is NOT the same NaN rule, but `fcsel`
after `fcmp` has the same shape problem) nor a test that its lowering refuses these opcodes cleanly. Fix: per row,
either state why it is x86-only in the table (encoding fact) or give arm64 the lowering and drop the flag; add one
arm64 `vir/bad` test that an x86-only opcode is a verifier/lowering error for arm64. CONFIRMED (rows and missing
lowerings); which rows would pay on arm64 is not measured.

**XB-11 (medium) `x86-operators` has become a grab-bag, and two of its rules are encoding facts done as VIR rewrites**
Commits f3356080eb (`halves_subtract`), ea909f0954 (`symbols_offset`). `src/arch/x64/vir/operators.cpp:1036,1103,
1241-1253`; `src/vir/pass/loop-constants.h:76` had to learn "(2^31 added is -2^31 subtracted: x86-operators)".
`x + 2^31 -> x - (-2^31)` is purely "which constant is an imm32": it belongs in the lowering's immediate selection
(emit `subq $-0x80000000`), not in a rewrite that a shared pass must know about and that any later canonicalising
simplifier run would undo. `symbols_offset` (ptradd(symaddr, k) -> symaddr+k unless GOT/TLS) is target-independent
(arm64's adrp/add takes an addend too) and sits beside the simplifier's own Symaddr handling
(`simplify/load-forwarding.cpp:106`). Harm: a shared header now depends on an x86 pass's behaviour; arm64 does
not get the vtable-pointer saving. Fix: move the first into `x64_vir_value_immediate`-level selection; move the second
to a shared pass with a host query "symbol takes an addend up to N". CONFIRMED.

**XB-12 (medium) x86 instruction selection happens at VIR build time, in the front ends**
Commits b8589d9b33, 887cedc9f7, 07aba3771b, 03721f5bb4. `src/include/codegen/lane-operations.h`,
`src/arch/x64/codegen/lane-operations.cpp`, `lane-shuffles.cpp` (plan_half/plan_spread/pshufb tables); C walker
`src/codegen/vir/lower-value.cpp:2321-2372` recognises an all-ones gather mask by callee name (`_mm256_set1_epi32`,
`_mm256_setzero_ps`, ...) and `walk_state->last_all_ones_vector_sym` (walk/statement.cpp:713).
`__builtin_shufflevector` is a target-independent operation with a VIR opcode (`Vshuffle`, which virprove and the
interpreter understand); the new planner instead emits `Op::X86 punpck*/pshufb/por` from the front end
(`shuffle()` returns false unless `b.targets_x86_64()`), so the passes, the interpreter and virprove see opaque x86
calls, and arm64 keeps the lane-by-lane path. Harm: the optimiser cannot reason about what the front end already
selected; every front end must call the same planner to get the same code. Fix (direction, not small): front ends emit
`Vshuffle`; the planning in lane-shuffles.cpp becomes the x86 lowering (or an x86 row) of `Vshuffle`. The gather-mask
recognition by callee name should be a constant test on the mask value in VIR. CONFIRMED.

**XB-13 (medium) Aggregate passing is classified by two complete, independent implementations** (answer to the ABI
question; pre-existing, the day's commits ea4e88e292 and 8d3f605671 touched one side each)
(1) C walker over `cc::AstQualifiedType`: `src/arch/x64/codegen/abi.cpp:23-399` (SysV eightbyte classes/merge),
`src/arch/x64/codegen/abi-win64.cpp:34` (`x64w_classify`), `src/arch/a64/codegen/abi.cpp:94` (HFA),
dispatch `src/codegen/vir/lower-call.cpp:117-460` (`virbuild_classify`).
(2) C++ (vir-build and sema2) and Rust over field lists: `src/codegen/gen/passing-rules.cpp` (AAPCS64 Linux+Apple,
SysV, Win64; shared by sema2 since 33fca422d5 of 12-23).
Then register assignment a third and fourth time: `X64Arguments` (x64 vir) and `a64_vir_arguments_assign`. Those
consume VIR's signature groups and do not re-classify, which is right. Harm: two classifiers must agree for a C
struct called across C/C++ TUs; ea4e88e292 (empty record under MS convention) is exactly a fix that had to be made
on one side. `bench/vcc-abi.py` checks each against clang, not against each other. Fix: the C walker builds the
`Field` list and calls `PassingRules`; delete the AST classifiers. CONFIRMED (two implementations); no disagreement
found by reading.

**XB-14 (low) Shared builder state names an x64 type**
Commit 8d3f605671. `src/codegen/vir/builder.h:143` (`X64ArgumentPosition *lowering_parameters` in the shared
`VirbuildContext`). Fix with XB-1 (target-neutral position record). CONFIRMED.

**XB-15 (medium) virprove's translation is a third, unanchored copy of VIR's semantics**
Commits ff3fa53e94 .. 3d36bde65e. `src/bin/virprove/translate.cpp` (2045 lines) beside `src/vir/interpret.cpp`
and `doc/SPEC-vir.md`/`verify.cpp`. Each opcode's meaning is written again (e.g. `Fmin/Fmax` at `:1392-1399`,
sdiv overflow at `:1048`, shift counts, Ext/Trunc, atomics as events); nothing compares translate.cpp with the
interpreter. The only net is 99 hand-written pairs (`src/test/virprove/right` 20, `wrong` 79), almost all about
memory/atomics/volatile — feac56cd58 ("fix proofs of wrong changes") shows the translation itself produced false
"proved" on day one (a switch with only its first case checked). `doc/PLAN-vir-alive2.md:47` says the translation is
trusted (KNOWN as a statement; no planned check). Harm: a wrong arithmetic row in translate.cpp gives confident
"proved" for a wrong simplifier rule. Smallest fix: a differential self-test with no solver — for each scalar opcode,
generate the one-instruction unit, run it in the interpreter on seeds and evaluate the Alive2 function on the same
inputs (or simpler: `wrong/` pairs generated per opcode by perturbing one operand/flag, so every `value_translate`
case has a must-refute pair). CONFIRMED.

**XB-16 (medium) What virprove cannot see is exactly this track's work**
Same commits. `translate.cpp:1017-1040` (`opaque`): every `Op::X86*` is an uninterpreted pure function named by
opcode, flags and immediates; a counterexample resting on one is "unknown". So `x86-operators`, `lane-moves*`,
`x86-vector-elements` rewrites (the blend_by_lanes width bug fixed in 038a52a284 is the type) can be neither proved
nor refuted, and the lowerings/allocator are out of scope (PLAN-vir-alive2.md:48, KNOWN). Also: in normal mode a real
counterexample is downgraded to "unknown" (exit 0) whenever the function has an exposed slot, reads a literal, or
stores an object's address (`virprove.cpp` check_unrolled, the three `Verdict::Unknown` returns after
`errors.isUnsound()`); documented in the plan's verdict table, but it means "none refuted" is weak for most real
functions. Fix: print the count of "counterexample, downgraded" separately from timeouts in the summary and make it
non-zero exit under a flag; give the x86 operators definitions over lanes (they are the instructions' semantics,
already needed by `interpret.cpp` if it runs them). CONFIRMED.

### OWNERSHIP

**XB-17 (medium) The inline-cost measurement borrows the live compile state and restores it by hand**
Commit bb853dd771. `src/codegen/vir/build-attempt.cpp:439-470` (`virbuild_optimized_cost`,
`virbuild_inline_cost_measure`), `src/codegen/unit-emit.cpp` (`codegen_measure_slot_run`). The measurement runs the
real builder rows (canon..if-conversion) on the function, sets and restores `e->vir_try` / `measures_inline_cost`
manually, and `virbuild_inline_callee` still sets `walk_state->stack_pointer_needed` while measuring. Harm: a
measuring run can leave state on the walker that the real compile of another function then reads (the flag is
function-scoped, so SUSPECTED harmless today; settle by checking where `stack_pointer_needed` is reset), and any early
return between set and restore leaks the mode. Fix: a scoped guard object for the mode, and make the callbacks
no-ops on walker state when `measures_inline_cost`. CONFIRMED (hand restore), SUSPECTED (leak reachable).

**XB-18 (low) Who owns a callee-saved register's save slot depends on pass order**
Commits dc42d85e90, cd5a8205f3. `src/arch/x64/codegen/lower.cpp` (`x64_allocated_registers_save`, after the
two-address conversion) vs `src/arch/x64/codegen/frame.cpp` (`x64_framefree_candidate/record`, `x64_frame_in_red_zone`).
The first commit gave slots after `frame_free` had been decided; the second clears `frame_free` afterwards. Harm: the
frame-free decision is now provisional and patched by a later step; the next consumer of `frame_free` between the two
reads a stale answer. Fix: decide the saved set before `x64_framefree_candidate`, or make that function take it as an
input. CONFIRMED.

### PERF

**XB-19 (high) Every mid-sized prebuilt function is built and optimised twice, whether or not anything calls it**
Commit bb853dd771. `src/codegen/vir/build-attempt.cpp:449-470`: `virbuild_inline_cost_measure` runs for each function
whose walker cost is in (30|80, 1000], with no check that the unit has a call to it or that it is inlinable; the
optimised body is discarded and the function compiled again from the walker. `virbuild_pass_row` (`:425`) finds
"canon"/"if-conversion" by `strcmp` over the 106 rows on each call. Harm: compile time of C++ units (many mid-sized
functions, few of them call targets) roughly +1 front half of the pipeline per such function; this is against the
"30x clang" goal and was not measured in the commit message. KNOWN as a mechanism (doc/PLAN-vir-inline.md:19), not as
a cost. Fix: measure lazily at the first call site that wants to inline it (memoise), and resolve the two row indexes
once. CONFIRMED by reading; the size of the cost needs `bench/cxx-fe-bench.py`/`vbench.py gate`.

**XB-20 (medium) `x86-operators` makes about ten whole-function walks plus a CFG build for every x86-64 function at -O1+**
Commits d3877642f5, 5a8e1eef1d, f3356080eb, ea909f0954. `src/arch/x64/vir/operators.cpp:1140-1253`:
`constants_broadcast`, `operators_combine` (several rule loops, `vir::cfg_build`), `low_lanes_last`, `halves_subtract`,
`symbols_offset`, each a separate pass over all blocks, each constructing a `vir::Editor`, with no early exit for a
function that has no vector value / no `Op::X86` (most C code). Two new walks were added this day for scalar rules.
Fix: one pre-scan that records "has X86/vector ops", "has I64 add/sub of 2^31", "has ptradd(symaddr)" and skip the
sub-passes whose bit is clear; fold the two scalar rules into one walk (or move them out, XB-11). CONFIRMED.

**XB-21 (medium) `x64_vir_function_lower` walks the function about ten times for one boolean each; the printer adds more**
Commits 9bb1d4c5e0, 5ca0dd90a1, dc42d85e90. `src/arch/x64/vir/function.cpp:~412-530` (has alloca / asm / returns-twice /
musttail-with-stack-args / EH ... ; `x64_vir_function_has_no_asm` called twice, `:609` and `:898`),
`vx_target_before_cold` scans all records; `print.cpp` `x64_frame_is_made_later`, `x64_end_is_reached`,
`x64_registers_written`; `frame.cpp` `x64_framefree_candidate` and `x64_frame_in_red_zone` are separate scans.
Fix: one "function facts" scan producing a bitset, at the top of the lowering, read by all of them (also the home for
XB-9's answer). CONFIRMED.

**XB-22 (low) String lookups on the allocation path**
Commit c4f1fec570 (uses), 887cedc9f7 (table). `x64_vir_vector_commutes` (`folds.cpp:268`) does up to 48 `strcmp`s per
query and is reached from the allocator's fixed-register query for every `Op::X86`; `x64_x86_operator_find`
(`simd.cpp:993`) is a linear `strcmp` over the table for each instruction the lane layer emits. Fix: falls out of XB-8
(flags in the row, enumerator instead of name). CONFIRMED; cost unmeasured.

### MEMORY

**XB-23 (low) Fixed 64-entry constant pools with a slow fallback**
Commit 93f0468cb8. `src/arch/x64/codegen/x64-internal.h:235,242` (`float_pool`, `vector_pool`, 64 entries),
`src/arch/x64/vir/moves.cpp` (`vector_pool_index`, linear scan; overflow emits `jmp 2f` + inline data).
Harm: a function with more than 64 distinct vector constants (a generated SIMD kernel, a big shuffle-table function —
exactly what 03721f5bb4 now produces through pshufb tables) silently gets a jump over data in the hot path per extra
constant, and each lookup is O(64). Fix: region-allocated growable pool keyed by a hash of the bytes. SUSPECTED as a
real-world hit (settle: count `.LCPV` entries per function over Skia's opts TUs).

No other memory finding: `slots_of_words` (d6b61de43f) is two words; `X64Arguments` allocates one array per
signature from the job region; virprove is a separate tool using the C++ library by design (exempted in
check-std-headers).

### CORRECTNESS (tripped over)

**XB-24 (medium, latent) A missing x86 mnemonic yields a wrong value, not an error**
Commits 887cedc9f7, b8589d9b33. `src/arch/x64/codegen/lane-operations.cpp:771-785`: `both()` returns `x` and
`shifted()` returns `v` when the mnemonic is not in the table; `src/arch/x64/codegen/simd.cpp:1076-1084`:
`x64_x86_by_count` ignores a failed lookup and uses code 0 (= `paddb`), `x64_operator_by_count` always returns true.
I checked every mnemonic literal used in lane-operations.cpp and lane-shuffles.cpp against the table: all present
today. Harm: the next typo or removed row is a silent miscompile. Fix: `VBUG`/`VCHECK` on lookup failure (or XB-8's
enumerators, which make it a compile error). CONFIRMED.

**XB-25 (low, SUSPECTED) Vector-lane and bit-field paths still add to an lvalue's offset without lowering its alignment**
Commit b38abeaa67 converted 29 sites to `codegen_lvalue_advance` (`src/codegen/codegen-internal.h`); about 20 raw
`offset +=` remain: `src/codegen/walk/expression.cpp:644,686,1558,1632,1635,2245,2252,5094,5098`,
`walk/statement.cpp:347`, `src/codegen/vir/lower-memory.cpp:797`, `vir/lower-value.cpp:1489,1716,1766,1805,1861,1885,
2161,2433,2439`. A lane store `l.offset += i*es` on a vector's lvalue keeps the vector's alignment claim — the bug
class the commit fixed for C objects. Harm: an over-claimed alignment reaches merge-stores / aligned vector moves
(`movaps` after 93f0468cb8's "aligned loads of 16 bytes are memory operands"). Settle: read each site for whether the
lvalue's `align` is consumed afterwards; a shape test storing lane 1 of an `aligned(32)` vector and reading `align` in
the VIR dump. Fix: make `offset` private to the helper (or grep-gate raw `offset +=` on `CodegenLvalue`).

**XB-26 (low) virprove tests are absent, not failing, when the prover is not configured; a per-file empty dump passes**
Commits ff3fa53e94, e5667aaf1c. `src/tests.cmake:465-471` registers `virprove-wrong/right` only `if(VCC_ALIVE2)`;
no CI job sets it (PLAN-vir-alive2.md:21, KNOWN). With the prover present the design is sound: `--expect` compares the
full verdict string, so a timeout ("unknown: time limit") or a missing `; expect` line fails
(`src/bin/virprove/virprove.cpp` `record`). Remaining hole: `run()` returns `summary.unexpected || pairs.empty()` —
only *all* files yielding no pair fails; one fixture whose before/after units are textually equal (or whose section
header is mistyped as the same pass twice) contributes zero pairs and passes silently. Fix: in `--expect` mode require
at least one pair per input file. Also `RLIMIT_DATA` death inside Z3 (abort, not `bad_alloc`) becomes "broken" and
exit 2 for the whole run — conservative, fine. CONFIRMED.

### Answers to the launcher's questions (short)

- *Target-independent decisions made in the x86 directory*: commutative operand choice (XB-4), min/max idiom (XB-3),
  symbol+offset and imm-negation (XB-11), shuffle planning (XB-12), one-pass argument placement (XB-1), late-frame
  validity (XB-7/9), load next to reader/memory-operand folding (rows `load-sink`, `address-sink*` are shared code but
  x86-only rows; the reader-side folds are in `arch/x64/vir/folds.cpp` + `codegen/copies.cpp`, twice: at lowering by
  adjacency and on records in `x64_load_operand_fold_at`, de99b7c99e/f3356080eb — they are complementary, no finding).
  Flags reuse (2be0bacb3a `negated_flags_set`, instructions.cpp:678) is correctly x86-specific and I found it sound.
- *What arm64 lost / did not get*: shrink-wrap under CFI on Linux; one-pass parameters; any lowering for
  Fmin/Fmax/Vconst/X86*; the 17 x86-only rows; it did get the shared save-point block order, the allocator's
  "operand kept for reload" fix (f3356080eb, shared `vir/register-allocation.cpp`), Bitcast in place, and the inline
  asm constant rules (00fd415796 is one shared function for C and both C++ paths — good).
- *ABI classifiers*: two (XB-13), plus two register-assignment walkers that do not classify.
- *Same identity at both levels*: yes for and/or identities (XB-2) and min/max (XB-3).
- *Frame invariants*: not in one place (XB-9, XB-18, XB-21). I found no path where a spill slot is read before the
  late frame given the printer's re-check, but that re-check is the only guard and part of it is a text grep.
- *virprove*: third copy, unanchored (XB-15); assumptions are printed, not silent, except the trusted translation and
  the downgrade of counterexamples (XB-16); tests cannot pass on a timeout, but do not exist without the prover (XB-26).

## Commit log

- 00f6fb3d33 — only skimmed (stat: 14 lines in `arch/x64/as/avx.cpp` + tests); no finding
- 9bb1d4c5e0 — read; ok (adds one more boolean walk, XB-21)
- ea4e88e292 — read; ok (one-sided ABI fix, see XB-13)
- 8d3f605671 — read; XB-1, XB-14
- b8589d9b33 — arch side read, `lane-shuffles.cpp` body skimmed; XB-5, XB-12, XB-24
- a361d40edb — read; ok (good dedup of `shift_words`)
- 887cedc9f7 — vir/arch side read, `simd.cpp`/`lower-value.cpp` parts skimmed; XB-6, XB-8, XB-12, XB-24
- 8fa4fc7082 — read; XB-10
- 07aba3771b — read; XB-8, XB-12
- 1e0cb90488 — read; XB-8
- 93f0468cb8 — arch side read; XB-5, XB-23
- 03721f5bb4 — read (lane-shuffles diff, header); XB-5, XB-12, XB-23
- bb853dd771 — read; XB-17, XB-19
- d3877642f5 — read; XB-3, XB-20
- d7bf8cd2eb — only skimmed (stat; 6 lines in pipeline.cpp); no finding
- b7e392670d — read; XB-3, XB-10
- 71a1f9a2ee — read; ok
- 5a8e1eef1d — read; XB-2, XB-3; its blend_by_lanes width bug fixed later by 038a52a284
- 038a52a284 — read; ok (fixes)
- 67181e2a9b — only skimmed (stat: message text); no finding
- 5ca0dd90a1 — read; XB-7, XB-9, XB-21
- b38abeaa67 — read; XB-25
- c4f1fec570 — read; XB-4, XB-22
- a9fb031ffb — only skimmed (stat; 7 code lines); relates to XB-12 (mask recognised by name)
- cdc3a01d38 — read; ok
- de99b7c99e — read; ok
- f3356080eb — read; XB-11 (halves_subtract), allocator part ok
- 24e71eaee1 — only skimmed (stat); no finding
- 2be0bacb3a — read; ok (checked NaN conditions: only single-setcc compares are negated)
- ea909f0954 — read; XB-11, XB-20
- dc42d85e90 — read; XB-18; patched later by cd5a8205f3
- f016319806 — only skimmed (stat); no finding
- d6b61de43f — read; ok (heuristic keyed by slot mod 128, documented as time-only)
- 946e2af5b4 — only skimmed (stat: one more pass row); no finding
- ad1cf2a200 — read; superseded same day by 00fd415796
- 0185194aaf — only skimmed (stat: pass row + merge-stores 6 lines); no finding
- 00fd415796 — read; ok (one shared `asm_immediate` for C and both C++ paths)
- cd5a8205f3 — read; XB-18
- fc7ea5adb1 — read; ok
- 082d822040 — read; ok
- ff3fa53e94 — `virprove.cpp`, `translate.h`, cmake read in full at HEAD; `translate.cpp` outline + selected parts (opaque, division, Fmin/Fmax, slots, assumptions) — skimmed; XB-15, XB-16, XB-26
- feac56cd58 — message + current code as above; XB-15
- e5667aaf1c — message + current code; XB-26
- 8c40689845 — message only; not read
- c279e370d0 — message only; not read
- 3d36bde65e — message only; not read
