# x86-64 back end: instruction selection, folds, printer — review notes

Commit 0482f43e06.  Scope: what `07-backends.md` did not read of `src/arch/x64/vir/` and
`src/arch/x64/codegen/`.  Read only; nothing was built or run, no behaviour was probed.  Paths are relative
to the worktree; `src/` is left out where the path starts with `arch/` or `codegen/`.  A finding of
`07-backends.md` is named by its title and not repeated.

## Coverage

Line counts (`wc -l`): the files in scope, with the two internal headers, are about 20,500 lines.

Read in full (about 15,200 lines):
- `arch/x64/vir/`: `instructions.cpp` (3,585), `folds.cpp` (1,567), `operators.cpp` (1,385), `moves.cpp`
  (1,105), `calling-convention.cpp` (588), `inline-assembly.cpp`, `vector-elements.cpp`,
  `lowering-internal.h`
- `arch/x64/codegen/`: `print.cpp` (2,350), `obj.cpp` (619), `copies.cpp` (492), `lower.cpp` (458),
  `abi.cpp` (508), `asm.cpp` (447), `effects.cpp` (444; its first 30 lines of macros skimmed), `dead.cpp`
  (212), `eh.cpp` (156), `vex.cpp` (152), `abi-win64.cpp` (113), `zero-idiom.cpp`, `extensions.cpp`,
  `frame.cpp`, `fp.cpp`, `tail.cpp`

Sampled (the lines named):
- `arch/x64/codegen/simd.cpp` (2,025): 1-230 (the operator plans), 874-884, 905-1245 (the operator table,
  shift and shuffle codes); the rest only as a function outline (`rg`).  The stencil selection (440-910) and
  the builtin tables (1,245-2,025) were not read.
- `arch/x64/codegen/lane-operations.cpp` (1,021): 1-130, 190-200, and the function outline
- `arch/x64/codegen/lane-shuffles.cpp` (431): the function outline only
- `arch/x64/vir/function.cpp`: 440-480, 500-550, 600-680 (register sets, the refusals before lowering)
- `arch/x64/codegen/x64-internal.h`: 40-60 and what `rg` showed

Only grepped: `codegen/vir/builtins-bit.cpp` (the population count guard), `codegen/vir/lower-value.cpp`
(who creates `ptestz` and the mask compares), `include/vir/opcode-table.h` (type masks), `TODO.md` (R24 list).
Not read: `x86-stencils.inc` (as asked), `arch/x64/as/` (the assembler that the text goes through).

So priority 1 and 2 are read in full; priority 3 is about one fifth read.  Findings on vector code come
from the lowering's side (`arch/x64/vir`), not from the builtin tables.

## State of the module

The lowering is a peephole selector over VIR in block order: `x64_vir_insn_lower` handles one instruction,
and every fold is "the next VIR instruction, one use, not spilled, no allocator edit between"
(`x64::vir_folds_into_next`, `x64_vir_fold_edits_check`).  Within that limit the integer code is good: load
folding into ALU operations and compares, read-modify-write forms, compare with memory, scaled index
addressing, `lea` for add and for multiplies by 3, 5 and 9, carry-flag reuse, byte-swapped loads,
high-byte extracts, `xorps` before `cvtsi2ss`, `callq *mem` for virtual calls, returns duplicated into the
body, a shrink-wrapped prologue, the red zone.  What is weak is everything with a vector register: nearly
all of it leaves the lowering as text (`X64OpRaw`), built with `snprintf`, with xmm14/xmm15 as fixed
scratch, and is assembled by `arch/x64/as` from that text.  r11, xmm14 and xmm15 are never given to the
allocator, and r10 is outside the set it is first offered.  No pass after the lowering sees more than 16 or
24 records.

## DUPLICATION

### [medium] [CONFIRMED] The mnemonic of a vector operator is chosen in four places

`x64_simd_float_plan` and `x64_simd_integer_plan` (`codegen/simd.cpp:45-171`), `arithmetic_mnemonic`
(`codegen/lane-operations.cpp:49-86`), the lowering's own `switch`es with string defaults
(`vir/instructions.cpp:2343-2350` neg, `2418-2434` shifts, `2998-3000` compares, `3347-3368` reductions)
and `x64_vir_simd_emit`'s name tests (`vir/moves.cpp:196-215`).  Each knows "paddb/paddw/paddd/paddq by
lane width" again.  `operator_code` (`lane-operations.cpp:194-200`) repeats `x64_x86_operator_code`
(`simd.cpp:1065-1073`), with the same `VBUG` text.  *Smallest fix:* one `constexpr` table (operation, lane
width) -> operator code in `simd.cpp`; the four places index it.

### [medium] [CONFIRMED] Every record is described three times, by hand

The printer's `switch` (`print.cpp:1194-2200`), the object path's `switch` with its own list of what it can
encode (`obj.cpp:20-95`, `239-616`), and the effects table (`effects.cpp:33-252`) plus the flow table
(`effects.cpp:391-441`) and `x64_copy_fields` (`copies.cpp:17-74`).  A new record needs five edits; the
effects table has a run-time net for a missing row (`effects.cpp:274-281`), the others have none.
*Smallest fix:* one descriptor row per record (mnemonic, operand shape, effects, flow, object encodable);
the printer and `obj.cpp` read the shape for the 60 or so regular records.

### [low] [CONFIRMED] The frame operand rewrite and the immediate narrowing are written per site

`print.cpp:1422-1424`, `1478-1482`, `1493-1501` narrow the same immediate three ways; the frame operand
rewrite (rsp-based, r12-based, Windows save area) is in `print.cpp` (`x64_memory_operand_append`), again
in `obj.cpp:97-117` and again for inline asm in `print.cpp:1704-1731`.

## ARCHITECTURE

### [high] [CONFIRMED] Vector code is text from the lowering to the assembler

`x64_vir_text_append` is the output of almost every vector instruction, and of `shlx`/`pext`, prefetch,
`vzeroupper` and the x87 result moves: `vir/instructions.cpp:1198-1212`, `1612-1731`, `2732-2770`,
`2819-2836`, `3037-3065`, `3296-3301`; `vir/moves.cpp:105-144`, `508-528`, `753-764`.  The consequences:
- No later pass knows what the text does: `effects.cpp:188-192` gives a raw record every register as read
  and written and makes it a barrier, so copy forwarding, load folding (`copies.cpp:105-108`, `350-352`),
  the red zone (`frame.cpp:44-48`), the zero idiom scan (`zero-idiom.cpp:42-44`) and the dead-record pass
  (`dead.cpp:102-105`, the whole function) stop at any vector instruction.
- The shrink-wrap decision finds register names in that text by substring search (`print.cpp:897-924`).
- With AVX each record's printed text is copied (`malloc`), cut into lines and rewritten with a `v` prefix
  by `x64_vex_rewrite` (`vex.cpp:124-150`, called per record at `print.cpp:1143-1144`), and every record
  that touches an xmm register is taken off the direct object path (`print.cpp:1167`).
- Mnemonics are compared as strings in the lowering and its passes: 26 sites in `vir/operators.cpp`, 58 in
  `codegen/simd.cpp`, more in `instructions.cpp:1623-1707`, `folds.cpp`, `moves.cpp:196-215`;
  `x64_x86_operator_is(c, "pxor")` is a `strcmp` (`simd.cpp:1047-1051`) and `x64_x86_operator_find` a
  linear scan of about 215 names (`simd.cpp:993-1002`).

*Smallest fix:* an `enum class X86Operator` generated beside `x64_x86_operators` (the passes compare enum
values; no string leaves `simd.cpp`), then one record `X64OpVector` {operator, three registers or a memory
operand, immediate, width} with a row in the effects table.  The text path stays for inline asm only.  This
is the precondition for most of the vector findings under GENERATED CODE.

### [high] [CONFIRMED] Instruction selection is a state machine over adjacent instructions

`x64_vir_insn_lower` has about twenty early-return pattern blocks before its `switch`
(`vir/instructions.cpp:834-1361`); a fold is announced by one instruction setting fields that a later one
reads and clears (`memory_value/_skip`, `scaled_*`, `rmw_*`, `test_*`, `compare_memory_*`, `big_endian_*`,
`vector_load`/`vector_address`, `fsetcc_*`, `carry_*`, `compare_condition`/`compare_block`,
`setcc_record`).  Nothing checks that a set field is consumed, and the conditions are positional: a value
used twice, a use one instruction further, or an allocator move between the two instructions loses the fold
(`vir/folds.cpp:644-659`).  The same folds are then tried again on records, in a window of 16
(`copies.cpp:149`, `254`, `342`).  *Smallest fix:* do the matching once before lowering, as a pass that
marks "this load is operand N of instruction M" on the function (the use counts and dominance are there),
so the lowering reads a mark instead of rediscovering adjacency; the record-level window then goes.

### [medium] [CONFIRMED] Rules are named after the program that needed them, and are as narrow

`vir/operators.cpp:1-33` and comments through `instructions.cpp` and `frame.cpp:26` name Skia, Stockfish,
zlib, Oscar, matmul and mandel as the reason for a pattern.  Two lowerings are right only because one
builtin creates their input: `ptestz`/`ptestc` always print `vptest %ymm, %ymm`
(`instructions.cpp:1702-1717`; `codegen/vir/lower-value.cpp:2459-2463` creates only the 256-bit ones), and
a zmm compare always reads its mask with `kmovw` (`1684-1700`; the table has dword and float rows only,
`simd.cpp:1469-1482`; a byte or word row would lose 48 or 16 mask bits).  *Smallest fix:* a `VCHECK` on the
operand type at both sites, so that a new builtin row fails loudly.

### [medium] [CONFIRMED] Wrong defaults where the opcode table says "cannot happen"

Vector shift names default to `psrad`, and I16x8 takes `psrlw` whatever the operation
(`vir/instructions.cpp:2418-2434`); neg defaults to `psubq` (`2343-2350`), compares to `cmppd`, reductions
to `paddq` (`3347-3368`), a splat's lane move to `shufpd` (`3135-3140`).  They are right today because
`include/vir/opcode-table.h:113-140` limits the types (Shl/Ashr of vectors: I32x4 only; Mul: I16x8, I32x4;
Neg/Not: I32x4, I64x2) and `x64_vir_value_is_supported` (`vir/folds.cpp:43-178`) refuses the rest, but the
type masks are enforced only by the optional verifier.  *Smallest fix:* `VBUG` in each `default`.

### [low] [CONFIRMED] Walker-era code still in `arch/x64/codegen`

`x64_order`/`x64_treg` and the temporaries mask (`lower.cpp:16-17`, `180-204`, with the refusal
"expression too complex (out of registers)") are reached only from the wide-displacement path of
`x64_record_emit_memory` (`lower.cpp:126-155`) and `fp.cpp:11-21`.  The VIR lowering never sets
`temporaries_in_use`, so that path would hand out r10 and r9 over allocated values; it is unreachable only
because `vir/function.cpp:508-548` and `vir/folds.cpp:1291` keep displacements in 32 bits.  Empty section
headers (`lower.cpp:235-239`, `444-446`; `abi.cpp:395`, `505-507`), file names in comments that no longer
exist (`twoaddr.c`, `print.c`, `abi-win64.c`, `fp.c`), `eh.cpp:2` "in the direct emitter",
`simd.cpp:1-8` describing the walker.  Extends "Comments and names still describe a fallback and a direct
emitter".  *Smallest fix:* make the wide path a `VBUG`, delete `x64_treg`.

### [low] [CONFIRMED] x86-64's inline asm uses `A64AsmOperand*` kinds

`vir/inline-assembly.cpp:31-55`; extends "`CodegenContext` is still arm64's emitter state".

### [low] [KNOWN] R24-61 (x86-64's own passes to `arch/x64/vir/`), R24-55 (`dead.cpp` removable), R24-59 (VEX rows)

### Refusals of valid programs (each is a compile error)

Beyond the list in `07-backends.md`:
- `vir/function.cpp:500-548`: a constant of another kind, a slot address past 2^30, a slot over 512 MiB or
  aligned above 65,536, a frame estimate over 1 GiB (the estimate is 16 bytes per VIR instruction plus the
  slots, so a function of 67 million instructions too).
- `lower.cpp:66-67`: over 4,194,304 records, "function too large".
- `vir/instructions.cpp:199-216`: moves on an unwind edge, an invoke with several edges; `1518-1520`
  `va_start` without a save slot; `1859-1860` a resume without its symbol; `484` an x87 code outside the
  enum.
- `vir/inline-assembly.cpp:66`, `71`, `160`, `191`, `230`, `244-245` and `asm.cpp:205-208`,
  `print.cpp:1686-1689`: operand kinds, label counts, and any asm that names r12 in a function with a local
  aligned above 16 (r12 is the realigned frame's base).  clang compiles the last one.
- `abi.cpp:453-456`: a vector of more than 256 packed bools with AVX; `abi.cpp:497-501`: caller and callee
  whose target features give different vector widths ([SUSPECTED] stricter than clang, which as far as I
  know rejects this only for some cases; settle against clang on a `target("avx2")` callee).
- `lower.cpp:220-223`: floating point with `-mno-sse`.
- `vir/moves.cpp:734`: a shuffle with no plan is a `VBUG`, `instructions.cpp:2409` a rotate by a register.
  [SUSPECTED] whether the builder can produce either; settle by reading `codegen/vir`'s shuffle and rotate
  lowering.

### House rules (one line each)

- `?:`: `vir/moves.cpp:12-17`, `837-842`, `871`, `991`; `vir/instructions.cpp:817-818`, `1052`, `1256`,
  `2013`, `2321-2322`, `2358`, `2392`, `2455`, `2614`, `3076`, `3342`; `vir/calling-convention.cpp:300`,
  `405`, `469`; `vir/function.cpp:469`; `print.cpp:112`, `268`, `271`, `323`, `696`, `854`, `1108-1111`,
  `1202-1208`, `1311-1315`, `1422-1424`, `2169-2179`, `2240`, `2276`; `abi.cpp:80`, `140-142`, `228`,
  `318`; `abi-win64.cpp:43-45`; `asm.cpp:130`, `162-164`, `178`, `408-417`; `eh.cpp:87-89`.
- Lambdas as helpers: `eh.cpp:110-129` (`gap`, captures by reference), `print.cpp:988-990`,
  `vir/calling-convention.cpp:564`, `vir/folds.cpp:827`, `862`.
- Comma statements: `vir/operators.cpp:152`, `201`, `233`; `vir/instructions.cpp:18`, `318`, `2970`;
  `print.cpp:295`, `367`, `626`; `lower.cpp:81-84`; `abi.cpp:111`, `130-134`, `320-324`; `vex.cpp:79-83`.
- Thread-locals: none new beyond `07-backends.md`'s (`dead.cpp:16`, `lower.cpp:58`).
- Unchecked allocation: `print.cpp:1025-1026` (below), `lower.cpp:258-259` (`realloc` of the debug rows).
- Environment variables: none in these files.

## OWNERSHIP

### [medium] [CONFIRMED] `eh_seen` is allocated unchecked, and a null one silently empties the table

`print.cpp:1025-1026` `calloc`s `e->walk_state->eh_seen` without a check; `print.cpp:1755` and
`eh.cpp:92-96`, `132-134` treat a null pointer as "no mark was printed", so every call site is dropped from
the LSDA and the function is written without handlers instead of failing.  It is freed on two of the
function's exits (`print.cpp:2301`, `2345`) and not on a `codegen_fatal_report` between.  *Smallest fix:*
`common::out_of_memory()` on null; take the bytes from the function's region.

### [low] [CONFIRMED] `x64_vex_rewrite` holds `malloc`ed text across appends that can fail

`vex.cpp:133-137`: `AutoFree copy`, then `vtext_append` calls, which grow the buffer; AGENTS.md says the
scoped cleanups do not run across a longjmp.  Same class as "A longjmp failure path with `malloc`ed scratch
on the way".  *Smallest fix:* use the thread's raw-text buffer as scratch, or see PERF below.

### [low] [CONFIRMED] Use counts are maintained by hand in the x86 operator pass

`vir/operators.cpp` moves uses with `use_moved` and at `913` leaves "the counts of what is unused now" as
they were; fixed limits of 256 replacements and 64 moved loads (`53-57`) end the pass early without a
report.  `x64_vir_copies_bypass` (`vir/folds.cpp:975-1012`) leaves the function ill-typed on purpose, so
the verifier cannot run after it.  *Smallest fix:* recount with `vir_uses_count` at the end of the pass;
count the times a limit was hit under `-fvir-stats`.

## PERF (compile time)

### [medium] [CONFIRMED] In an AVX function each record's text is allocated, copied and rescanned

`print.cpp:1143-1144` calls `x64_vex_rewrite` for every record printed; it `malloc`s a copy
(`vex.cpp:133`), finds lines with `memchr`, scans each for `%xmm` byte by byte (`72-85`) and looks the
mnemonic up by a linear walk of the VEX form table with a `strlen` per row (`vex.cpp:35-41`).  Building
with `-mavx2` therefore costs a heap call per machine instruction.  *Smallest fix:* have the printer write
the `v` form itself for the record kinds that name an SSE instruction (`X64OpMov`, `Ld`, `St`,
`Fadd..Fdiv`, `Fxor`, `Fcmp`, `Cvt*`, `Fsqrt`, `Alum`), and run the rewrite only on `X64OpRaw`.

### [medium] [CONFIRMED] The direct object path encodes through mnemonic strings, and loses most functions

`obj.cpp:188-207` builds "addl", "imulq", "movss" as strings (`snprintf` at `587`) for `as::x64_insn` to
look up again.  The records it cannot encode fall back to text for the assembler to parse
(`obj.cpp:93-94`): `Cmpm`, `Testm`, `Alum`, `Rmw` (the folds the lowering works hardest for), `Fcmp`,
`Fsetcc`, `Cvt*`, `Fld`, `Bswap`, `Adjsp`, `Return`, `Tailcall`, `Rep`, every raw record, and the prologue
and epilogue, which exist only as text.  Extends "x86-64 object output switches items per record".
*Smallest fix:* encode the four memory-operand records and `Return` (the operand builder
`x64_encode_memory` is there), then measure how many items a function has.

### [low] [CONFIRMED] Effects are decoded again by every scan

`x64_record_effects` is called per record by the two-address walk's frame test (`frame.cpp:19`), the red
zone test (`frame.cpp:44`), the shrink-wrap test (`print.cpp:910`), the zero idioms (up to 24 records
ahead per `mov $0`, `zero-idiom.cpp:31-52`), copy forwarding and both load folds (16 ahead each,
`copies.cpp:201`, `254`, `342`).  Bounded, so linear, but the constant is five to eight decodes per record.

### [low] [CONFIRMED] Label symbols on the object path are found by name

`obj.cpp:145-161`: one entry per bucket; a miss formats `.LBB<fn>_<n>` and looks it up as a string.

## MEMORY

### [medium] [CONFIRMED] Two record buffers of 192 MiB reserved per context

`lower.cpp:10-28`: `X64_RECORD_MAX` 2^22 records times 3 times 16 bytes, twice (`records`,
`two_address_records`).  Address space only, and unmapped by `x64_context_free`; part of "About 6 GiB
reserved per worker context".  The factor 3 is for the two-address pass ("adds at most two records per
record"); I did not find a check of it in that pass.  *Smallest fix:* `VCHECK` the bound there.

### [low] [CONFIRMED] Fixed pools decide generated code

64 float and 64 vector constants per function (`07-backends.md`, "Fixed limits"); what happens past the
limit is under GENERATED CODE (constants built in registers or placed in `.text`).

## GENERATED CODE (where the output is worse than clang -O2, by reading)

Ordered by how much code each touches.  "clang" is what clang -O2 emits for the same construct as I know
it, not from a run; every comparison here is [CONFIRMED] for what vcc emits and unmeasured for its cost.

### [high] [CONFIRMED] Folds and flag reuse stop at "the next instruction"

See ARCHITECTURE.  What it costs in code: a compare whose branch is not the next instruction becomes
`setcc; movzbl; ... test; jcc` (`vir/folds.cpp:1516-1566`; flags are reused inside one block only); a load
used twice is never a memory operand; an induction variable's `add` and its compare meet only when
adjacent.  clang's selector works on the block's DAG and has none of these limits.

### [high] [CONFIRMED] Three or four registers are withheld from the allocator

r11 always (`vir/moves.cpp:12-13`); r10 is outside the set at `vir/function.cpp:468`, and one of r10/r11
is the lowering's temporary (`667-671`); xmm14 and xmm15 always (`function.cpp:468`: 14 vector registers;
`instructions.cpp:810`).  Their fixed uses: the two-address conversion (`print.cpp:112`), division
(`instructions.cpp:3193-3214`), float-equality selects (`655-686`), `X64OpFsetcc` (`print.cpp:2077-2079`),
the stack protector (`print.cpp:656`, `852`), GOT loads (`lower.cpp:109-115`), vector sequences
(`instructions.cpp:1198-1211`, `2352`, `2765`, `2945`, `3014`, `3045`, `3167`, `3357`; `moves.cpp:661`).
clang has no reserved scratch.  In loops with many live values this is spills.  *Smallest fix:* give the
scratch to the allocator as a clobber of the instructions that need one (it has call clobbers already).

### [medium] [CONFIRMED] Two-address conversion after allocation, so copies the allocator did not see

`print.cpp:56-139`: `d = a op b` with `d != a` gets `mov a, d` (always 64-bit); non-commutative with
`d == b` goes through r11 or xmm15 (three instructions).  The allocator is not told that `d` and `a` want
the same register.  The AVX path keeps the same shape: the rewrite only adds `v` and repeats the
destination (`vex.cpp:117-121`), so `vaddsd %xmm1, %xmm0, %xmm0` follows a `vmovaps` that the three-operand
form made unnecessary; only `x64_vir_simd_emit` uses a real three-operand form, and only when `d != a`
(`vir/moves.cpp:105-123`).  *Smallest fix:* a tie hint from the lowering to the allocator for `Sub`, shifts
and the SSE operations; under AVX print `Fadd..Fdiv` with three operands and drop the copy.

### [medium] [CONFIRMED] Scalar and vector float negate and absolute value: four instructions

`vir/instructions.cpp:2732-2770`: `pcmpeqd %xmm14,%xmm14; pslld/psrld; pxor/pand; movaps`, all text.
clang: one `xorps`/`andps` with a constant-pool operand.  *Smallest fix:* a pool constant (the pool is
there, `X64OpFld`) and `Fxor`/an `and` record with a memory operand.

### [medium] [CONFIRMED] `mul` of I32x4 is the 11-instruction SSE2 sequence even with SSE4.1 or AVX

`vir/instructions.cpp:1198-1212`; `pmulld` is chosen only for 256- and 512-bit registers
(`simd.cpp:1206-1210`, `lane-operations.cpp:73-76`).  *Smallest fix:* test `X86_FEATURE_SSE4_1` at 1198.

### [medium] [CONFIRMED] Float and vector `select` is a branch

`vir/instructions.cpp:545-628`: compare, `jcc` over a move.  clang: `minss`/`maxss`, `cmpss` + `andps`/
`andnps`/`orps`, or `blendvps` with SSE4.1; for vectors always branch-free.  Integer select is `cmov`
(good); a float-equality select is two `cmov`s through r11 (`655-686`).

### [medium] [CONFIRMED] Stack arguments: `sub`/`add` of rsp around each call

`vir/instructions.cpp:1941-1942`, `2169-2170` emit `X64OpAdjsp` before and after every call with stack
arguments, and for a Microsoft-convention callee around every call (32 bytes of shadow space, `1918-1919`);
printed as `subq $n, %rsp` / `addq $n, %rsp` (`print.cpp:1588-1617`), with a `.cfi_def_cfa_offset` each
time in a frame without rbp.  clang reserves the largest outgoing area once in the prologue.  *Smallest
fix:* take the maximum over the function's calls into the frame size and address arguments from rsp.

### [medium] [CONFIRMED] Prologue and epilogue: a frame pointer by default, saves by `mov`

`print.cpp:1106-1111`: `pushq %rbp; movq %rsp, %rbp` unless the function is a frame-free leaf
(`frame.cpp:8-15`: no calls, no slots) or was given an rsp frame (`vir/function.cpp:713`); callee-saved
registers are stored to frame slots with `movq` (`asm.cpp:211-215`, `print.cpp:275-290`, `857-871`) where
clang uses `push`/`pop` (1-2 bytes against 4-5 each, and no `sub` when the pushes align the stack).  The
stack protector's compare goes through r11 (`print.cpp:654-657`).

### [medium] [CONFIRMED] Block operations: `rep movsb`/`rep stosb` early, and with fixed registers

`vir/folds.cpp:28-41`: a copy over 128 constant bytes or of variable size, a zero fill over 256 bytes and
any fill with a non-zero byte become `X64OpRep` (`print.cpp:2188-2196`) with rdi/rsi/rcx (and rax) loaded
(`vir/calling-convention.cpp:282-300`).  clang calls `memcpy`/`memset` for variable sizes and uses SSE or
AVX moves for constant ones; `rep movsb` for a 129-byte copy is slow on CPUs without FSRM, and a short
`rep stosb` pays the microcode start-up.  Small copies use 8+4+2+1 pieces, not two overlapping moves
(`folds.cpp:1373-1405`), and a record argument's address is reloaded before each piece
(`instructions.cpp:1961-1968`).  *Smallest fix:* 16-byte `movups` pairs for constant sizes to 128 bytes,
overlapping the tail; a splat for non-zero fills; a libc call for variable sizes.

### [medium] [CONFIRMED] Vector constants past the pool, or on Windows, are data inside `.text`

`vir/moves.cpp:753-764`: the bytes behind a `jmp 2f`, loaded RIP-relative; `508-528` builds splats through
a general register.  Each use pays a taken jump.  *Smallest fix:* grow the pool (an array of 64) and use
`.rdata` on Windows as the jump tables do (`print.cpp:1160-1164`).

### [low] [CONFIRMED] Smaller integer items

- `setcc` is always `setcc r8; movzbl r8, r32` (`print.cpp:1507-1516`): clang zeroes the register first
  (`xor`), which avoids the dependency on its old value; the `movzbl` is emitted also when only the byte
  is stored.
- Division: the divisor always moves to r11 (`vir/instructions.cpp:3193-3214`); no `idiv mem`.
- Multiply by a constant: shifts, 3, 5, 9 by `lea` (`1415-1436`), everything else `imul`; clang combines
  `lea` and shift for 6, 7, 10, 12, 25 and so on.  `add reg, reg` is always `lea` (`1450-1457`).
- `clz` is `bsr` + `xor`, `ctz` is `bsf` (`3425-3440`), never `lzcnt`/`tzcnt` with BMI or LZCNT, and
  only where the operand is known non-zero (`folds.cpp:63-65`); the general case is the builder's.
- u64 to f64 is three `cvtsi2sd`, a constant built at run time, `mulsd`, `addsd` (`2683-2702`).
- Atomics: `lock xadd` and `xchg` through a temporary always, no `lock add` when the result is unused;
  an atomic store is always `xchg` (`3369-3416`).
- `va_start` stores four constants through a register (`vir/calling-convention.cpp:573-585`).
- Local-exec TLS is `movq %fs:0, r; leaq x@TPOFF(r), r` and then the access (`print.cpp:1858-1881`);
  clang folds it into the access (`movl %fs:x@TPOFF, %eax`).
- The upper-half-clear analysis does not know `Rotl`, `Popcnt`, `Bswap`, `Ctz`, `Clz`, `Ori`, `Xori`
  (`vir/folds.cpp:850-901`, `1431-1435`; `extensions.cpp:22-49` has `Bswap` but no rotate): a redundant
  `movl r, r` after them.
- The zero idiom looks 24 records ahead for dead flags and gives up at any raw record
  (`zero-idiom.cpp:26-52`), so `mov $0` stays in vector loops.
- x87: every operation loads both operands from memory and stores the result
  (`vir/instructions.cpp:377-485`); results cross to xmm through text with `sub`/`add` of rsp (`339-364`).

### [low] [CONFIRMED] Smaller vector items

- Unsigned lane compares rebuild the sign mask each time, five to seven instructions
  (`vir/instructions.cpp:3037-3065`); no `pminu*`+`pcmpeq` form, no constant-pool mask.
- `Vbitsel` without AVX is `pand/pandn/por` through xmm15; `Vinsert` goes through a `pshufd` swap
  (`3296-3301`); `Vs2f` of F64x2 goes through a general register (`2819-2836`).
- A broadcast of a general register is `vmovd` to xmm14 then the broadcast (`1659-1663`) where AVX-512
  has `vpbroadcastd %r32, %zmm`.
- [KNOWN] no FMA on x86-64 (R24-71).

## BUGS

### [medium] [SUSPECTED] System V classification of a union depends on member order

`abi.cpp:109-114`: a 16-byte vector at offset 0 is classified SSE+SSEUP only when both eightbytes have no
class yet; otherwise the function returns `false`, which is MEMORY.  For `union { int i[4]; __m128 v; }`
the array sets INTEGER, INTEGER first and the vector then makes the union MEMORY; with the members in the
other order the vector sets SSE, SSEUP and the array merges both to INTEGER, so the union goes in two
general registers.  The psABI merges per eightbyte in both orders (INTEGER wins), and the bool-vector case
four lines above (`104-108`) does merge.  `__float128` has the same test (`abi.cpp:117-118`).  A wrong class
is a silent ABI break against clang- or gcc-built code.  *What would settle it:* the two unions as an
argument and a result through `vtest`'s ABI cross with clang.  *Smallest fix:* `x64_abi_class_merge` for
both eightbytes instead of the test for no class.

### [medium] [CONFIRMED] A failed `calloc` drops every exception handler of the function

See OWNERSHIP (`print.cpp:1025-1026`).  The result is a compiled function whose calls have no landing pads.

### [low] [SUSPECTED] `pushq %r12` inside an inline-asm template shifts rsp-relative operands

`vir/inline-assembly.cpp:263-264`, `339-340`, `359-360` wrap a template in `pushq %r12`/`popq %r12`.  The
red zone is safe (a raw record keeps the function out of it, `frame.cpp:44-48`), but in a frame addressed
from rsp the template's memory operands are printed with `stack_pointer_delta` (`print.cpp:1711-1714`),
which a push inside the text does not change.  *What would settle it:* whether a function with such an asm
can have an rsp frame (`spframe` at `vir/function.cpp:713`); if it can, the operand is 8 bytes off.
*Smallest fix:* `X64OpPush`/`X64OpPop` records around the raw record, counted in the delta.

### [low] [SUSPECTED] `x64_frame_is_made_later` misses rsp's short names

`print.cpp:897-899` searches raw text for the callee-saved registers and `%rsp` but not `%esp`, `%sp`,
`%spl`; `%r12d` and the like match through the `%r12` prefix.  A raw record that names only a short form
of rsp before the prologue point would be judged frame-independent.  The lowering's own text never does;
user asm (`X64RawUser`) is not exempt from the scan and would be the only source.  *What would settle it:*
whether user asm can stand before `X64OpPrologue` (the save point's placement in `vir/function.cpp`).

### [low] [CONFIRMED] Checked and found in order

So that they are not rechecked: `%al` for variadic calls is the number of vector registers used; sibling
calls only without stack arguments; `vzeroupper` before calls and returns when ymm was used; U2f and F2u
of 64 bits and `clz(0)` are refused by `x64_vir_value_is_supported` and done by the builder; population
count without POPCNT is expanded by the builder (`codegen/vir/builtins-bit.cpp:11-17`), so
`vir/function.cpp:521-527` is not a refusal in practice; `x64_vir_flags_are_of_result`
(`vir/folds.cpp:1416-1479`) tests the last record's register and size only, which holds because it is
asked right after that record is emitted; load folding refuses any store, call, barrier or write of an
address register between the load and its reader (`copies.cpp:350-363`); the dead-record pass keeps flags
live across writers (`dead.cpp:138-142`); a narrow write counts as a read of its register
(`effects.cpp:314-318`); the text of an AVX function is rewritten to VEX forms, so no legacy SSE
instruction follows 256-bit code (`vex.cpp`, `print.cpp:1134-1144`, user asm excepted).  [KNOWN] R24-82
(`sdiv` of the minimum by -1), R24-2, R24-107.
