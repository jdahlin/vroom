# arm64 lowering, arm64 records and shared code generation — review notes

Commit 0482f43e06.  Scope: what `07-backends.md` left unread: `src/arch/a64/vir/`, `src/arch/a64/codegen/`,
`src/codegen/` without `codegen/vir/`, `src/include/codegen/gen.h`.  Read only; nothing was built or run, no
behaviour was probed.  Paths are relative to the worktree; `src/` is left out where the path starts with
`arch/` or `codegen/`.  Findings of `07-backends.md` are not repeated; where one is extended it is named by
its title.  Two of its bugs (arm64 q8-q15 restore, longjmp through a returned frame) were fixed in #1636.

Three readers made these notes: the reviewer (arm64) and two delegated readers (D1: `codegen/gen/`; D2: the
rest of shared `codegen/`).  A finding from a delegated reader is marked (D1) or (D2); the reviewer did not
read those lines again unless the finding says so.

Tags: `[high|medium|low]`, then `[CONFIRMED]` (follows from the code read), `[SUSPECTED]` (with what settles
it) or `[KNOWN]` (in `TODO.md` or `doc/`).

## Coverage

Read in full by the reviewer:
- `arch/a64/vir/`: `instructions.cpp` (1,092), `lowering-internal.h` (382), `moves.cpp` (423),
  `address-folds.cpp` (284), `compares.cpp` (322), `memory.cpp` (350), `calling-convention.cpp` (576),
  `calls.cpp` (243), `vectors.cpp` (440), `inline-assembly.cpp` (304)
- `arch/a64/codegen/`: `opt.cpp` (2,710), `obj.cpp` (1,105), `eh.cpp` (201), `darwin.cpp` (253), `asm.cpp` (207),
  `abi.cpp` (138)
- `codegen/rec/copies.cpp`, `rec/slot-values.cpp`, `rec/slots.h`

Read in part by the reviewer:
- `arch/a64/codegen/print.cpp` (758): 18-82, 194-270 (the immediate expansions); the rest only as a function
  outline.  The `.cfi_*` output was not read.
- `arch/a64/codegen/func.cpp`: 300-345, 380-500, 525-640; `a64-internal.h` 60-200; `memory-access.cpp` 60-225
- `arch/a64/vir/function.cpp`: 254-282, 336-372, 575-648; `returns-and-jumps.cpp` 1-60; `switch.cpp` 15-80
- `codegen/vir/lowering-driver.cpp` 480-680 (sibling calls); `vir/pass/vectorize.cpp` 700-745, 868-880, 1690-1720

Read in full by D1: `codegen/gen/function-builder.cpp`, `gen/passing-rules.cpp`, `gen/coroutine-frame.cpp`,
`include/codegen/gen.h`.

Read in full by D2: `codegen/debug-unit.cpp`, `debug-frame.cpp`, `eh-table.cpp`, `data-objects.cpp`, `prepass.cpp`,
`function-output.cpp`, `chunk-commit.cpp`, `condition-fold.cpp`, `known-bits.cpp`, `rec/*`, `flow/*`,
`musttail.cpp`, `symbol-*.cpp`, `references.cpp`, `expression-effects.cpp`, `expression-queries.cpp`,
`local-variables.cpp`, most of `opt/*`.  In part: `psabi-warnings.cpp` (1-60, 222-270, 330-419),
`opt/control.cpp` (1-40).

Not read by anyone: `codegen/opt/sibling-values.cpp`, `opt/tail-borrow.cpp`, `opt/mulconst.cpp`;
`codegen/walk/expression.cpp` and `walk/statement.cpp` (priority 4, not started); the rest of
`arch/a64/codegen/print.cpp`; `arch/a64/codegen/` files outside the task's list (`expr*.cpp`, `builtins`, ...).

Two corrections to the task's scope: `codegen/debug-frame.cpp` is not CFI (it is `-g`'s locals, scopes, ranges
and inline trees); CFI is `.cfi_*` text from the arch printers and was not reviewed.  The LSDA call-site table
is `arch/a64/codegen/eh.cpp` (read) and x86-64's `print.cpp` (not read); `codegen/eh-table.cpp` holds the type
table and action chains.

## State of the module

The arm64 path is VIR -> `arch/a64/vir` (one function per VIR instruction, 16-byte `A64Record`s out) ->
the record passes of `opt.cpp` (from `-O1`) -> `a64_function_finish` (frame, tail calls, tbz relaxation, jump
tables) -> `print.cpp` or `obj.cpp`.  The lowering is careful about what the allocator promised: every
operand it cannot find is a named refusal, not a guess.  The price is that a refusal is a compile error
(there is no fallback), and several refusals depend on where the allocator put a value.

Instruction selection is spread over three layers that do not know of each other: VIR's passes, the
lowering's adjacency peepholes (`address-folds.cpp`, `compares.cpp`), and the record pass `fold`
(`opt.cpp:1487-2388`).  The last does the most arm64-specific selection (madd/msub, bit-field instructions,
shifted operands, multiply by constants, byte-load merging) on machine records, after allocation, with
nothing that verifies it, and not at `-O0`.  That is the main structural finding for generated code.

Floating point, NEON, atomics and `ccmp` are opaque encoded words (`A64OpWord`): the record passes treat each
as reading every register, so floating-point code gets almost no record clean-up, and every pass has to
remember the rule by hand.

The shared part (D1, D2) is in better shape than its age suggests: the ABI rules read as right with two
exceptions below, the encodings of the EH and debug tables check out, and the weak points are fixed-size
tables that are fatal on valid input, unchecked allocations, and debug info written as assembler text.

## DUPLICATION

- [medium] [KNOWN] R24-90.  `print.cpp:18-82` and `obj.cpp:23-95` (move immediate), `print.cpp:194-270` and
  `obj.cpp:203-249` (add immediate), and the load/store offset expansion are the same algorithm written twice;
  `-S` = `-c` rests on keeping them equal by hand.  Fix: one expansion to records before both (also removes the
  x17 hazard under BUGS).
- [medium] [CONFIRMED] The three-layer instruction selection: shifted or extended operand, `[base, index]` and
  `smaddl` are folded in `arch/a64/vir/address-folds.cpp:66-160` and again in `opt.cpp:1694-1790`; extensions
  in VIR's `redundant-extensions` and in `opt.cpp`'s `exts`; slot forwarding in VIR's `slot-forwarding` and
  `dead-stores` and in `opt.cpp`'s `slots`.  See ARCHITECTURE for which to keep.
- [low] [CONFIRMED] "address of a frame offset into a scratch, then `ldr/str q`" is written three times:
  `arch/a64/vir/moves.cpp:127-135`, `calls.cpp:15-24`, `calls.cpp:231`.  One helper.
- [low] [CONFIRMED] `obj.cpp:886-897` and `:1070-1080`: the `mrs` system register lookup twice.
- [low] [CONFIRMED] (D1) Splitting a value into byte pieces three times: `gen/function-builder.cpp:856-888`,
  `:1099-1119`, `:1811-1837` with `:1882-1907`; two `piece_bytes` (`:279`, `:1759`); three landing-pad builders
  (`:1636-1690`).
- [low] [CONFIRMED] (D2) `codegen_data_object_emit` has five tails (`data-objects.cpp:585-927`), the TLV
  descriptor twice (`:722-848`), two identical branches (`:896-916`); two identical relocation structs
  (`codegen-internal.h:554`, `:901`); returns-twice names in three places (`prepass.cpp:1093-1096`,
  `:1107-1110`, `opt/tail.cpp:63-66`).

## ARCHITECTURE

- [high] [CONFIRMED] arm64 instruction selection lives in a record pass.  `opt.cpp`'s `fold` is the only place
  that makes `madd`/`msub` with an addend, `ubfx`/`ubfiz`/`sbfiz`, 32-bit and logical shifted operands,
  shift-add for a multiply by a constant (`fmulk`, `:2100-2172`) and merged byte loads (`fbswap`).  The
  lowering leaves `mov`+`madd` for it on purpose (`arch/a64/vir/calling-convention.cpp:486-491`,
  `lowering-internal.h:161-184`).  Consequences: none of it at `-O0`; none of it is seen by `-fvir-verify`,
  `-fvir-check` or the interpreter; each fold needs its own liveness reasoning on records.  Fix, smallest
  first: move one fold at a time into the lowering (it already has the use counts and the adjacency test),
  starting with multiply by a constant and `madd`; or a target row on VIR as x86-64's `x86-operators`.
- [medium] [CONFIRMED] Per record pass, whether VIR's passes make it redundant (by reading; the counters of
  `bench/record-passes.py` settle each):
  - liveness: needed by the others.
  - `copies` (twice): redundant in principle (the allocator coalesces); it still removes the lowering's own
    moves (Trunc/Ext/Proj, loads from a register).  Keep until the lowering stops making them.
  - `slots`: overlaps `slot-promotion`, `slot-forwarding` and `dead-stores`; acts on spill slots and on slot
    accesses the lowering makes.  It is the riskiest pass (the 2026-12-24 entries of
    `doc/CODEGEN-miscompiles.md`) and the first candidate for removal if its counter is near zero.
  - `exts`: overlaps `redundant-extensions`; still catches extensions the lowering itself makes.
  - `dead`: needed while any of the others runs.
  - `fold`: not redundant; see above, it should move, not go.
  - `flags`: removes a repeated compare and makes `sub`+`cmp` one `subs` (`:2409-2528`); flags are not VIR
    values, so this belongs in the lowering (as `carry_follows` already is), not in VIR.
- [medium] [CONFIRMED] `A64OpWord` is opaque to every pass (roles "reads all").  Read as handled correctly in
  `copies` (`opt.cpp:2543`, `rec/copies.cpp:33-34`), `backward` (`:573`), `slots` (`:764`, `:772`), `exts`
  (`:1152`), `fold` and `dead`; but each is a hand-written special case, and a new pass that forgets it
  miscompiles floating-point code only.  Fix: roles for the word families that matter (fmov, fadd.., ldr/str
  d/q), or an assertion in the liveness builder that a pass declared how it treats words.
- [medium] [CONFIRMED] Folds are adjacency peepholes ("used once, by the next instruction, no allocator edit
  between": `address-folds.cpp:13-52`, `compares.cpp:73-104`, `:243-321`).  Whether a fold happens depends on
  instruction order after VIR's passes and on where the allocator put an edit; `address-clone` exists to make
  the order right.  This is cheap and predictable, but it makes generated code fragile under unrelated pass
  changes.  A shape test per fold (`bench/vir-shape.py`) is the guard.
- [low] [CONFIRMED] (D1) `FunctionBuilder` has about 120 public members and mixes the target layer with the
  emitter; magic numbers (`function-builder.cpp:1607-1627` TLS kinds 5-8, `:1755` sret `0xffff`, `:749-754`);
  generated-looking names left in (`first_operand_306`, `:329-331`, `:423-428`, `:1341-1344`); `gen.h:2-3` has a
  cut sentence.
- [low] [CONFIRMED] (D2) The fixed-function name table is indexed by position with no `static_assert`
  (`symbol-name.cpp:52-138`).  Largest functions: `prepass.cpp:947` (388 lines), `data-objects.cpp:77` (345) and
  `:585` (342), `debug-unit.cpp:1752` (274), `function-output.cpp:184` (200).
- [low] [CONFIRMED] Stale comments: "the direct emitter" (`arch/a64/vir/instructions.cpp:738`, `:767`,
  `calling-convention.cpp:26`, `:57`, `arch/a64/codegen/eh.cpp:2`, `asm.cpp:38`), file names `opt.c`, `as.c`,
  `fp.c`, `value.c` (`lowering-internal.h:161`, `memory.cpp:173`, `obj.cpp:44`, `func.cpp` frame comment);
  `asm.cpp:9-18` is a comment for a function that is no longer there.
- House rules, one line each: `?:` throughout (`arch/a64/vir/instructions.cpp:266-270`, `:314`, `:479-484`;
  `address-folds.cpp:88-143`; `compares.cpp:161-300`; `memory.cpp:155-320`; `vectors.cpp:124-429`;
  `opt.cpp` about 40 places from `:140` to `:2490`; `obj.cpp:122`, `:311`, `:320-322`, `:377-379`, `:417-432`,
  `:528-532`, `:925`, `:932-940`; `print.cpp:251-252`; `darwin.cpp:117-119`, `:197-198`; D2: `data-objects.cpp`,
  `prepass.cpp`, `function-output.cpp`, `chunk-commit.cpp`, `condition-fold.cpp`, `known-bits.cpp`,
  `opt/switch*.cpp`, `debug-unit.cpp:1765-1766`).  Lambdas as helpers: `calling-convention.cpp:118`,
  `eh.cpp:149`; D1 `function-builder.cpp:463-473`, `:497-522`, `:964-972`, `:1009`, `:1211`, `:1607`; D2
  `data-objects.cpp:85`, `debug-unit.cpp:1505`, `debug-frame.cpp:206`.  Thread-locals: `opt.cpp:64-65`, `:328`,
  `:616`, `:828`, `:2411-2413`, `:2594-2595`; `obj.cpp:798`; `rec/copies.cpp:16`; `arch/a64/vir/function.cpp:33`;
  D2 `prepass.cpp:146-147`, `opt/tail-borrow.cpp:480-482`.  Comma operators as statement separators throughout
  `instructions.cpp` and `print.cpp`.  No `getenv` in the files read; `VCC_NOOPT`/`VCC_REC_STATS` are read
  elsewhere into `unit->cleanups_disabled`/`record_statistics` (`func.cpp:535-545`).

## OWNERSHIP

- [medium] [CONFIRMED] (D1) `PrebuiltFunctions::destroy` frees three of seven arrays
  (`gen/function-builder.cpp:2083-2092`); the object is `calloc`ed, so no destructor runs: a leak per C++ TU
  in vccd.  Fix: free all seven, or make them members with destructors.
- [low] [CONFIRMED] (D1) `returns_twice` is read through an `atomic_ref` while the array can be reallocated
  (`gen.h:804-817`); `on_stack` is never set (`gen.h:456`).
- [low] [CONFIRMED] (D2) `codegen_debug_frame_store` leaks on its early return (`debug-frame.cpp:113-115`).
- [low] [CONFIRMED] `a64_vir_vectors_cross_call` answers "true" when its own allocation fails
  (`arch/a64/vir/function.cpp:276-279`): safe, but an out-of-memory that silently changes generated code.

## PERF (compile time)

- [medium] [CONFIRMED] (D2) All of `.debug_info` and `.debug_abbrev` is written as assembler text and
  assembled again (`debug-unit.cpp`); inlined-subroutine output is quadratic (`:1399-1463`, `:1332`, `:1347`,
  `:1370`).
- [medium] [CONFIRMED] (D2) Inline sizes go through one mutex that serialises workers (`prepass.cpp:704-716`,
  `:858-862`).
- [low] [CONFIRMED] (D1) A `Signature` costs 2-3 heap allocations per call site (`gen.h:290`,
  `function-builder.cpp:159`, `:167`, `:1567`); eight `Array`s per function (`gen.h:744-753`); linear
  `debug_events` and `label_entry` (`:2094-2131`).
- [low] [CONFIRMED] (D2) Data emission per byte and per bit (`data-objects.cpp:234-235`, `:603-604`, `:190-205`,
  `:158-160`, `:43-51`, `:1036-1053`); `-Wpsabi` keeps a linked list searched per call (`psabi-warnings.cpp:49-51`,
  `:236-265`).
- [low] [CONFIRMED] `a64_eh_pad_node` is a linear search per invoke (`arch/a64/codegen/eh.cpp:32-34`):
  invokes x landing pads.  `a64_test_branch_relax` encodes every record once more just to count words
  (`func.cpp:327-333` through `a64_record_word_count`, `obj.cpp:612-621`) in every function with a `tbz`.
- [low] [CONFIRMED] The record passes run seven walks over the records plus liveness after VIR has already
  done the same optimizations; the cost is in `bench/record-passes.py`'s numbers, not judged here.

## MEMORY

- [low] [CONFIRMED] `a64_commit_relax` reserves 4 GB of address space per thread for `cum`
  (`obj.cpp:798-805`), used only by functions over 1 MB.  It counts against the memory footprint goal only as
  reservation; a `malloc` of `npt + 1` words would do.
- [low] [KNOWN] R24-152 unchecked allocations: `arch/a64/codegen/eh.cpp:67`, `:112-115`; D2 `prepass.cpp:554-559`,
  `:613-618`, `debug-frame.cpp:61`, `:117`, `:147`, `:574`, `:633-635`, `:659`, `:705-708`, `debug-unit.cpp:1271`,
  `:1888-1898`, `:1906`.
- [low] [CONFIRMED] (D2) `debug_ranges_join` sorts `malloc`ed memory before all of it is written
  (`debug-frame.cpp:61`, `:70`); `debug_die_add` writes 8 slots without a bound (`debug-unit.cpp:165-172`).

## GENERATED CODE (arm64, against clang -O2)

By reading only: each line says what the lowering emits and what would be better.  None was measured.

Addressing and memory
- [high] [CONFIRMED] No pre- or post-index addressing anywhere (no record for it: `instruction.h` has `Ld`,
  `St`, `Ldx`, `Stx`, `Ldp`, `Stp` with offset only).  A pointer-bumping loop is `ldr x, [p]; add p, p, #8`
  where clang has `ldr x, [p], #8`.  Needs a record form and a fold of Load/Store with the adjacent Add.
- [high] [CONFIRMED] No `ldp`/`stp` outside prologue, epilogue and tail calls: two adjacent 8-byte loads or
  stores (struct copies, spills around calls, argument set-up) are two instructions.  A record peephole on
  adjacent `Ld`/`St` of the same base is the smallest fix.
- [high] [CONFIRMED] Small `memcpy`/`memset` inline (up to 128/256 bytes, `calling-convention.cpp:307-321`) is
  one 8-byte `ldr`+`str` through x16 per word, then 4, 2, 1 (`memory.cpp:325-347`): 16 instructions for 64
  bytes where clang has 4 (`ldp q; stp q`), and a 15-byte tail takes three pairs where two overlapping
  accesses do.  Zeroing is `str xzr` per 8 bytes, not `stp xzr, xzr` or `movi`+`stp q`.
- [medium] [CONFIRMED] Vector loads and stores take a base register only (`vectors.cpp:71-84`); the pointer
  and chain folds exclude vector accesses (`address-folds.cpp:32`, `:85`).  Every vectorized loop pays one
  `add` per access where `ldr q, [x, x, lsl #4]` or `[x, #off]` is free.  A vector spill, reload or stack
  argument is `add x16, x29, #off; ldr q, [x16]` (`moves.cpp:127-135`, `calls.cpp:15-24`, `:231`) where
  `ldr q, [x29, #off]` is one instruction.
- [medium] [CONFIRMED] A floating-point load or store of a global goes through x16 and `fmov`
  (`memory.cpp:146-150`, `:176-179`, `:238-248`, `:266-267`): `adrp; ldr x16, [..]; fmov d0, x16` where
  `adrp; ldr d0, [x, :lo12:sym]` is the direct form.
- [medium] [CONFIRMED] The chain fold rejects I32 (`address-folds.cpp:79`) and looks at operand `b` only (no
  commuted form): `add w, w, w, lsl #k` and `add x, x, w, sxtw` on the left operand come from the record
  `fold` or not at all.
- [low] [CONFIRMED] An offset the instruction cannot encode becomes `mov x17, #off; add x17, base, x17;
  ldr rd, [x17]` (`obj.cpp:383-391`): the register-offset form `ldr rd, [base, x17]` saves an instruction.
  Large frames pay it on every slot access beyond 32 KB (or 255 for unaligned offsets).
- [low] [CONFIRMED] `prfm` is always `pldl1keep` at offset 0 (`obj.cpp:561-564`): `__builtin_prefetch`'s
  write and locality arguments are dropped.

Constants and arithmetic
- [medium] [CONFIRMED] A floating-point constant other than zero is a GPR `mov` (up to four `movz`/`movk`)
  and `fmov` (`moves.cpp:50-65`): no `fmov d, #imm8` for 1.0, 2.0, 0.5 ..., no literal pool.  Five
  instructions for an arbitrary double where clang has `adrp`+`ldr`, one where clang has `fmov #imm`.
- [medium] [CONFIRMED] Multiply by a constant: a power of two is `lsl` in the lowering; `(2^n+1) << s`,
  `2^n-1` and -1 only in the record pass (`opt.cpp:2100-2172`); anything else `mov`+`mul`.  At `-O0` always
  `mov`+`madd`.  clang also does two-step forms (x*10, x*100).
- [medium] [SUSPECTED] Division and remainder by a constant: the lowering has `sdiv`/`udiv` and
  `sdiv`+`msub` only (`instructions.cpp:311-334`); `rg "Umulhi|Smulhi|magic"` finds no rule in
  `vir/pass/simplify/rules.cpp` that makes a multiply-high from a division (only `:2229`, commutativity), and
  `codegen/opt/` has `sdivpow2`.  So `x / 10` is a `udiv` (about 4x a `umulh` sequence on small cores, more
  on a division-heavy loop).  Settle: a shape test of `x / 10` at `-O2`.
- [medium] [CONFIRMED] `madd`/`msub` with an addend, `smaddl`/`umaddl`, `ubfx`/`ubfiz`/`sbfiz`, merged byte
  loads: record `fold` only (`opt.cpp:1727-1759`, `:1826-1987`, `:2190-2371`), so not at `-O0` and never across
  an opaque word.
- [low] [CONFIRMED] (D1) A bit-field load is always `shl`+`shr` and a store rewrites untouched pieces
  (`gen/function-builder.cpp:890-895`, `:1099-1119`) where `ubfx`/`bfi` is one instruction; `mixed_overflow`
  is about 30 instructions (`:494-562`); a 128-bit shift goes through masks (`:1009-1013`).

Compares, flags, selects
- [medium] [CONFIRMED] Select is `csel`/`fcsel` only (`instructions.cpp:543-565`; zero through `wzr`,
  `calling-convention.cpp:454-461`): no `csinc`, `csinv`, `csneg`, `cset`/`csetm` from a select of constants;
  the constants are materialized first.  `c ? x + 1 : x` is `add; csel` where `cinc` is one.
- [medium] [CONFIRMED] The `tst`/`tbz` fold feeds only a branch (`compares.cpp:297`), not a select or a
  `cset`; compare chains are integer only (`compares.cpp:89`: no `fccmp`); a `ccmp` immediate outside 0..31
  goes through x17 (`compares.cpp:139-147`).
- [medium] [CONFIRMED] Flags are reused only for carry tests (`instructions.cpp:15-41`) and for an adjacent
  `sub`+`cmp` (`opt.cpp:2486-2500`): `x & m` followed by a compare with zero is `and; cmp` not `ands`/`tst`
  unless the branch fold caught it, and `adds`/`subs` results are not compared with zero for free.

Calls, frames, registers
- [medium] [KNOWN] R24-72.  d8-d15 are offered to the allocator only at `-O2`, without unwind tables, and
  when no vector lives across a call (`arch/a64/vir/function.cpp:344-347`); with `-fasynchronous-unwind-tables`
  (the default on Linux) a double across a call is spilled.
- [medium] [CONFIRMED] A sibling call needs every argument in a register (`calls.cpp:126-131`) and no result
  in memory (`codegen/vir/lowering-driver.cpp:625-626`); clang also tail-calls when the callee's stack
  arguments fit in the caller's own incoming area.
- [low] [CONFIRMED] TLS: the address is always computed into x0 with x1 clobbered, local-exec included
  (`instructions.cpp:822-836`, `calling-convention.cpp:400-404`, `obj.cpp:573-579`): two registers taken from
  the allocator and a move out, where clang's `mrs xN; add; add` uses any register.
- [low] [CONFIRMED] (D1) AAPCS64 on Linux extends narrow arguments to 64 bits in the caller
  (`gen/function-builder.cpp:677-682`) although the callee may not rely on it; Apple's callee extends again
  what Apple's caller already extended (`:661`, `:1714`).  Aggregates passed in registers go through memory
  or byte pieces (`:1773-1909`); `va_arg` through two slots (`:413-432`, `:335-341`).
- [low] [SUSPECTED] (D1) Every `goto *p` of a function jumps through one shared block
  (`gen/function-builder.cpp:1954-1963`, `:2047-2058`): one indirect branch for the whole interpreter loop,
  which defeats the branch predictor on threaded code.  Settle: the VIR of a computed-goto dispatch loop.
- [low] [CONFIRMED] (D1) A coroutine frame holds every slot and one place per value that crosses a
  suspension, reloaded per block (`gen/coroutine-frame.cpp:136-187`, `:265-273`).

Atomics
- [medium] [CONFIRMED] A load is always `ldar` and a store always `stlr` (`instructions.cpp:711-731`): VIR
  carries no memory order, so `memory_order_relaxed` pays for acquire/release (a relaxed counter read in a
  hot loop is the common case).  Only exchange, add and compare-exchange exist as VIR operations (`swpal`,
  `ldaddal`, `casal` with LSE; an LL/SC loop without; no outline-atomics call), so and/or/xor/nand/sub are
  compare-exchange loops from the builder [KNOWN, R24-16 for the builder's side].

Floating point and NEON
- [medium] [KNOWN] R24-71 no fused multiply-add outside C on arm64.
- [medium] [CONFIRMED] Record clean-up stops at every FP or NEON word (ARCHITECTURE above): a redundant
  `mov` or reload next to an `fadd` stays.
- [low] [CONFIRMED] (D2) Constant data in a named section is writable (`function-output.cpp:216-220`,
  `:69-73`); switch value tables are always plain `.rodata`; EH type cells are emitted per (function, type)
  (`eh-table.cpp:224-237`).

Read as equal to clang: popcount (`fmov; cnt; addv; fmov`), ctz (`rbit; clz`), bswap (`rev`), the `cmp`+`ccmp`
condition table (checked by hand), cbz/cbnz/tbz fusion on a branch, the variadic register save area, the
callee kept in x16 across a sibling call's epilogue (`func.cpp:427-448`), far `tbz` inverted over a `b`
(`func.cpp:308-375`), conditional branch relaxation over 1 MB (`obj.cpp:794-852`).

## BUGS and correctness risks

### arm64 lowering and records (reviewer)

1. [high] [SUSPECTED] `vectors.cpp` picks encodings by "I16x8, else 32-bit lanes" with no refusal for other
   lane types.  Shifts (`:176-195`): `lane = 32` unless I16x8, so an I64x2 shift is encoded as `.4s`, with the
   count masked to 5 bits: wrong result, no diagnostic.  The count is read from `insns[in->b].b` without a
   check that `in->b` is a constant.  Multiply (`:145-174`): `word |= d_value` for 64-bit lanes gives
   `mul v.2d`, an encoding that does not exist.  `Neg`, `Vrev`, `Vreduce`, `Vinsert`, `Vextract`, `Vf2s`
   (`:196-203`, `:355-431`) have the same two-way choice.  The loop vectorizer refuses a 64-bit multiply
   (`vir/pass/vectorize.cpp:877`); its shift rule and the builder's GNU vector operations
   (`typedef long v2di __attribute__((vector_size(16)))`, `v << 3`) were not followed.  Settle: whether the
   verifier or the builder keeps I64x2/I8x16 `Shl`/`Mul`/`Neg` away from arm64.  Smallest fix, right either
   way: `a64_vir_fail` in the default of each lane switch.
2. [medium] [CONFIRMED by reading, KNOWN as R24-90's hazard] The printer and encoder use x17 for an immediate
   or offset they cannot encode (`obj.cpp:245-248`, `:383-391`; `print.cpp:252-269`), and the lowering uses
   x17 itself (`compares.cpp:139-147`, frame addresses).  A `St` of x17 or an `Addi` with `rn == x17` whose
   immediate does not fit is silently wrong.  Nothing checks it.  Fix: an assertion in `a64_encode_record`
   that `rd`/`rn` is not x17 on the expanding paths (three lines), until the expansion moves in front.
3. [medium] [SUSPECTED] v8-v15 are callee-saved in their low 64 bits only, and a call's clobber mask leaves
   them out (`calling-convention.cpp:301-305`, `:385-386`).  A 128-bit value in v8-v15 across a call is safe
   only because `a64_vir_vectors_cross_call` (`arch/a64/vir/function.cpp:254-`) turns those registers off for
   the whole function; its liveness walk past line 282 was not read.  It counts `Memcpy`/`Memset` only when
   "big", so a helper call the lowering makes for another instruction (128-bit division, soft-float, TLS
   descriptor `blr`, atomics without LSE if outlined) is the case to check.  Settle: list every lowering that
   emits `bl` and compare with `vir::op_is_call`.
4. [medium] [CONFIRMED] Refusals that depend on allocation or reject valid programs; each is a compile
   error, there is no fallback:
   - `constant_remainder` (`instructions.cpp:323-324`): a remainder's operand landed in x16.
   - `longjmp` (`instructions.cpp:813-816`): the buffer operand landed in x16.
   - `memcpy_address_without_register` (`memory.cpp:322-324`): the constraint exempts only `Slotaddr`
     (`calling-convention.cpp:434-441`); a `Symaddr` address is SUSPECTED to reach it.
   - `memset_nonzero_byte` (`memory.cpp:312-314`): a small inline memset of a non-zero byte.
   - `exceptions_lowering`: a move on an unwind edge, or on the normal edge of an invoke with several results
     (`instructions.cpp:970-975`, `:985-993`); `Proj` of anything else (`:1039-1040`); no resume symbol (`:1057`).
   - `musttail` with stack arguments, late arguments or a stack-protector canary (`calls.cpp:123-125`).
   - `too_many_edge_moves` at 1,024 edge branches in one block (`moves.cpp:406-407`); a large `switch` lowered
     as a branch chain is the input to try.
   - `exchange_with_slot`, `swapped_operands`, `vector_spill_move_scratch_taken` (`moves.cpp:318-321`,
     `:232-233`, `:288-290`); `vector_fma_without_register`, `vector_compare_without_scratch`
     (`vectors.cpp:117-119`, `:310-312`); `indirect_callee_without_register` (`calls.cpp:154-156`, `:189-191`);
     `argument_not_in_register` (`calls.cpp:64-66`); `operand_without_location` (`moves.cpp:90`, `:194`;
     `calls.cpp:92-94`); `inline_assembly` (`inline-assembly.cpp:93`, `:123`, `:173`, `:182`); `call_operands`
     (`calls.cpp:45-46`); `lowering_parameter`, `parameter_not_in_register` (`calls.cpp:217-225`);
     `constant_not_materializable`, `float_constant_not_fconst`, `float_operand_without_register`,
     `move_between_register_classes`, `unknown_edge_move` (`moves.cpp:45`, `:57`, `:96`, `:106`, `:348`);
     `unsupported_instruction` (`instructions.cpp:1078-1089`); and `07-backends.md`'s three.
   - Fatal limits: "too many landing pads" and "too many calls for the exception table"
     (`arch/a64/codegen/eh.cpp:36-37`, `:47-48`); 1,024 inline asm statements with `%=` (`asm.cpp:72-76`);
     with inline asm in the function no branch is relaxed: `tbz` beyond 32 KB and a conditional branch beyond
     1 MB are errors (`obj.cpp:726-737`); `adr` to a label beyond 1 MB (`obj.cpp:937-947`).
   Fix for the allocation-dependent ones: a constraint in `calling-convention.cpp` that keeps the operand out
   of x16, as is done for other operands, so the refusal becomes unreachable.
5. [low] [SUSPECTED] Stack parameters and Darwin's `va_start` are read from `[x29 + 16 + off]`
   (`calls.cpp:230-241`, `instructions.cpp:883-884`): wrong if a `Param` or `va_start` is lowered in front of
   the shrink-wrapped prologue.  Settle: the save-point rule in `arch/a64/vir/function.cpp` (not read).
6. [low] [SUSPECTED] The `slots` record pass removes stores across calls.  Invokes are fenced by external
   labels (`eh.cpp:19-26`, `:46-63`) and asm goto got the same fence (`inline-assembly.cpp:286-291`); a plain
   `setjmp` in the function relies on VIR having kept such slots in memory.  Not confirmed either way.
7. [low] [CONFIRMED] `rec/copies.cpp:16`: `rw[256]` is a silent cap on rewrites per block (a missed
   optimization, not a miscompile, as read).
8. [low] [CONFIRMED] `.gcc_except_table` is `"a"` without the function's group
   (`arch/a64/codegen/eh.cpp:144-145`): a COMDAT function's table stays when the function is discarded
   (size, and a relocation to a discarded section for the linker to resolve).
9. [low] [CONFIRMED] `darwin.cpp` rewrites `-S` text line by line: `.Lx` -> `Lx` anywhere a `.L` follows a
   non-identifier character, including inside a string literal of `.asciz` (`:238-241`); `.weak` definedness
   is a scan of the whole text per directive (`:33-52`, quadratic in weak symbols).  The object path does not
   go through it.

Checked and found right: the flags pass resets at words, calls, TLS sequences and asm, and jump-table targets
are external labels (`switch.cpp:64-67`); `setjmp`'s result and TLS's x0 are fixed by constraints; HFA
classification (`abi.cpp`), Apple's stack packing and variadic rules in `calling-convention.cpp`; the tail
call keeps a register callee in x16; branch relaxation's index arithmetic (`obj.cpp:806-851`).

### Shared code generation (D1)

10. [high] [SUSPECTED] Apple arm64 passes `__int128` without the even-register rule
    (`gen/passing-rules.cpp:296-297`; `arch/a64/vir/calling-convention.cpp:180-183` skips a register only for
    `!darwin`).  The reviewer's recollection of LLVM's Darwin convention is that a split i128 does start at an
    even register (only 16-byte-aligned structs differ).  Settle: `clang -S` of `f(int, __int128)` for
    arm64-apple-macos, or `bench/vcc-abi.py --host`.  Mixed vcc/clang objects break if wrong.
11. [medium] [SUSPECTED] Windows `long double` and `__float128` are classified without testing `microsoft`
    (`gen/passing-rules.cpp:269-277`).  [KNOWN in part: Windows is paused for long double.]
12. [low] [CONFIRMED] An alignment of 65,536 or more corrupts the access flags (`function-builder.cpp:829`,
    `:925`: log2 16 reaches the volatile bit); group size and alignment are truncated (`:142`, `:151`);
    `musttail` survives being made an invoke (`:1577-1593`); `filter_pad` is dead and writes a 67-word array
    unchecked (`:1642`); `goto *p` without a label is refused with the wrong message (`:2048`); a vector field
    of any size goes to registers on arm64 (`passing-rules.cpp:216-227`); a fragment constructor drops
    `-fwrapv` (`function-builder.cpp:230-236`); unchecked indices (`:2027`, `passing-rules.cpp:166-167`,
    `gen.h:797-817`, `coroutine-frame.cpp:331`).
    Refusals: `passing-rules.cpp:321`, `:324`, `:337`, `:349`, `:355`, `:364`, `:422`; `function-builder.cpp:275`,
    `:2042-2064`; `coroutine-frame.cpp:142`, `:294`.

### Shared code generation (D2)

13. [medium] [CONFIRMED] `codegen_expression_has_side_effects` answers "no" by default for builtins that
    store or do not return (`expression-effects.cpp:50-77`: `__sync_*` compare-and-swap and lock release,
    `setjmp`/`longjmp`, prefetch, non-temporal stores, x86 add-with-carry): its callers drop the expression
    (`walk/statement.cpp:2339`, `:644`, `codegen/vir/lower-value.cpp:2202`, `walk/expression.cpp:2365`,
    `prepass.cpp:1368`).  Fix: the default is "yes" and the pure builtins are listed.
14. [medium] [CONFIRMED] Fixed EH table limits are fatal on valid C++: 32 catch types (`eh-table.cpp:37-38`),
    32 action chains (`:146-148`), 32 handlers in a chain (`:128-130`), 64 bytes of exception specifications
    (`:65-68`); the limits are in `codegen-internal.h:574-599`.  Fix: growable arrays.
15. [medium] [SUSPECTED] An overriding designator leaves the earlier initializer's bytes and relocations
    (`data-objects.cpp:120-121`, `:177-178`).  Settle: `struct { void *p; } x = { .p = &a, .p = 0 };` against
    clang.
16. [medium] [SUSPECTED] A mutex is held across a `longjmp` of the failure path (`prepass.cpp:710`,
    `:596-597`): a job that fails there leaves vccd's other workers blocked.
17. [low] [CONFIRMED] The CU's ranges miss functions in other ELF sections (`debug-unit.cpp:1779-1791`); a
    TLS variable with a `section` attribute is not `T` (`data-objects.cpp:659`, `function-output.cpp:207-239`);
    the LSDA's type-table offset is a uleb128 whose length depends on the alignment it precedes
    (`eh-table.cpp:183-191`, `:211`); Darwin gets ELF's `.pushsection` (`eh-table.cpp:228`); `unit->once` is
    dereferenced when null (`prepass.cpp:515`); `volatile` is treated differently on the two sides of a folded
    condition (`condition-fold.cpp:51-53`, `:131`, `:255`).
    Refusals: `debug-unit.cpp:215-216` (more than 96 abbreviation shapes, `VBUG`); `data-objects.cpp:85-95`,
    `:397-399`, `:35`; `prepass.cpp:88-91`, `:114-118`; `references.cpp:59-62`; `musttail.cpp:14-16`;
    `function-output.cpp:151-152`.  Limits without a message: `data-objects.cpp:68`, `:378`;
    `function-output.cpp:25`; `references.cpp:53`; `prepass.cpp:844`; `symbol-name.cpp:312-314`;
    `opt/tail.cpp:108-110`.

## What to do first

1. A refusal in every lane switch of `vectors.cpp` (bug 1): a few lines, turns a possible silent miscompile
   into an error.
2. Settle `__int128` on Apple arm64 (bug 10) and the side-effect default (bug 13): both are small and both
   can produce wrong programs.
3. Constraints that make the allocation-dependent refusals unreachable (bug 4).
4. For generated code, in order of expected gain per line of work: `ldp`/`stp` and wide copies for inline
   `memcpy`/`memset`; frame-relative and indexed addressing for vector and FP accesses; post-index
   addressing; `fmov #imm` and literal FP constants; `csinc`/`cset` selects; division by constants in VIR's
   simplifier (helps x86-64 too).
5. Move `fold`'s selection into the lowering one fold at a time, then measure which record passes still
   change anything, and delete those that do not, `slots` first.
