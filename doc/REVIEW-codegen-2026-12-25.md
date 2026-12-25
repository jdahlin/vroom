# Review of code generation: what the repository review left unread, 2026-12-25

**The compiler's code generation is sound where it was read as a sceptic, and
slow in the code it emits for structural reasons, not for a missing pass
here or there:** instruction selection that only sees the next instruction,
a register allocator without a cost model, vector code carried as text, and
an optimizer that knows little about C++ memory.

[REVIEW-repo-2026-12-25.md](REVIEW-repo-2026-12-25.md) read about 9.5k of the
back ends' 68k lines and VIR's data structures and pass table, and said that
address folding, instruction selection and generated-code quality were not
judged.  This is the rest: five read-only reviewers at main `0482f43e06`,
one report each in [review-repo-2026-12-25/](review-repo-2026-12-25/).
Nothing was built or run.  Every "clang emits X" is from the reviewers'
knowledge of clang, not from a run, and no cost was measured.

| Report | Scope | Read in full | Not read |
|---|---|---|---|
| [08-x64-backend.md](review-repo-2026-12-25/08-x64-backend.md) | `arch/x64/vir`, `arch/x64/codegen` | the lowering, folds, operators, moves, calling convention, printer, encoder, copies, dead, effects, ABI | four fifths of `simd.cpp` and the lane files, stencil selection |
| [09-a64-shared-codegen.md](review-repo-2026-12-25/09-a64-shared-codegen.md) | `arch/a64/vir`, `arch/a64/codegen`, shared `codegen/` | the arm64 lowering, `opt.cpp`, `obj.cpp`, `gen/`, debug info, EH table, data objects, prepass | the `.cfi` output, `opt/sibling-values`, `tail-borrow`, the C walker |
| [10-vir-core.md](review-repo-2026-12-25/10-vir-core.md) | allocator, checker, verifier, interpreter, analyses | `register-allocation.cpp` (all 4,186 lines), the checker, slot colouring, verifier, interpreter | `parse.cpp` 760-1125, how the lowerings apply the allocator's edits |
| [11-vir-passes-builder.md](review-repo-2026-12-25/11-vir-passes-builder.md) | the optimizer | the simplifier, value numbering, load forwarding, slot promotion, if-conversion | the vectorizer's code generation, most of the builder |
| [12-vir-loops-stores-builder.md](review-repo-2026-12-25/12-vir-loops-stores-builder.md) | loop, store and control-flow passes, the builder | about 40 pass files | the vectorizer's body and epilogue, `lower-control.cpp`, `lowering-driver.cpp`, most of `lower-value.cpp` and `lower-call.cpp` |

Still unread after both reviews: the vectorizer's vector body, remainder and
reduction epilogue (about 2,500 lines), most of the builder's call and value
lowering, x86-64's SIMD tables, arm64's CFI output, `lower-asm.cpp`,
`lower-soft-float.cpp` and the C walker (legacy, due to go).

Six findings were read a second time by the author of this summary and are
marked **checked**; the rest is one reviewer's reading.

## Bugs to fix first

1. **A stack overwrite in the compiler** (12, checked).
   `codegen/vir/lower-memory.cpp:977`: `std::array<uint32_t, 8> part` takes
   `n / chunk` entries.  With AVX2 and no AVX-512BW the chunk is 32 bytes
   and `n` goes to 512, so a vector of 288 to 512 bytes writes 9 to 16
   entries.  Size the array 16.
2. **if-conversion can place an instruction before its operand** (11,
   checked: the omission is there, reachability is not shown).
   `vir/pass/if-conversion.cpp:317-322` tests an arm instruction's operands
   `a` and `b` against the merged condition's members, not `c`: a `select`
   or `fma` whose third operand is one of the compares.
3. **arm64 vector shifts have no 64-bit lanes** (09, checked and narrowed).
   `arch/a64/vir/vectors.cpp:176-195` takes "16-bit, else 32-bit" lanes for
   a constant shift.  Add, subtract and negate of `i64x2` are right (the
   size bit is set at line 57), so the report's item is about shifts only;
   whether the vectorizer hands arm64 an `i64x2` shift was not traced.
   Refuse in the default.
4. **Apple arm64 `__int128` in an odd register** (09, suspected).
   `arch/a64/vir/calling-convention.cpp:180-183` skips the even-register
   rule for Darwin; clang's Darwin convention is believed to keep it for
   `__int128`.  One `clang -S` settles it.
5. **A failed `calloc` writes a function without its landing pads** (08).
   `arch/x64/codegen/print.cpp:1025-1026`.
6. **Small volatile aggregate copies may lose `volatile`** (12, suspected).
   `codegen/vir/lower-memory.cpp:1004-1017`.
7. **Fixed limits that reject valid programs**: 32 catch types, chains and
   handlers per function (`codegen/eh-table.cpp`), 512 value operands on one
   instruction (`vir/register-allocation.cpp:592-595`, checked), and the
   allocation-dependent arm64 refusals (x16 as a remainder operand or a
   `longjmp` buffer, 1,024 edge branches).  With no fallback each is a
   compile error that a small source change makes appear.
8. **`codegen_expression_has_side_effects` says "no" by default** for
   builtins that store (`codegen/expression-effects.cpp:50-77`, checked: the
   default looks at the arguments only).  C walker.

## Why the generated code is slower than clang's

**Instruction selection sees one instruction ahead.**  On both targets a
fold or a flag reuse happens when the use is the next instruction, and is
lost otherwise (x86-64: `vir/instructions.cpp:834-1361`, `folds.cpp`;
arm64: the folds of `address-folds.cpp` and `compares.cpp`).  arm64's
`madd`, `msub`, `ubfx`, shifted operands and multiply by a constant are not
selected in the lowering at all: they live in the record pass `opt.cpp`
`fold`, which does not run at `-O0`, is checked by nothing, and stops at
every floating-point or NEON word.  A selection step that works on VIR's use
counts, before allocation, replaces both.

**The register allocator has no cost model.**  About twenty local rules with
fixed numbers, each tuned on one program.  Eviction ranks by distance in
instruction index, not by loop depth or spill cost; `likely` has no reader.
A value has no home register, so after an eviction in a loop it comes back
in any free register and the back edge moves it every round.  Constants and
addresses are made again after every join.  A block reached by computed
`goto` starts with everything in memory.  x86-64 withholds r11, xmm14 and
xmm15 (and r10 in one set) as fixed scratch.  The allocator itself was read
in full and no path was found where a wrong register is read.

**Addressing and memory on arm64.**  No pre- or post-index forms, no
`ldp`/`stp` outside the prologue, vector and floating-point accesses through
a base register only, inline `memcpy` eight bytes at a time through x16
(16 instructions for 64 bytes).  Floating-point constants are a general
register `mov` and an `fmov`.  Atomic loads and stores are always
`ldar`/`stlr`, because VIR carries no memory order.

**x86-64 vector code is text.**  It leaves the lowering as formatted
mnemonics (`X64OpRaw`), so every record pass treats it as a barrier that
reads and writes everything, mnemonics are compared with `strcmp`, and the
object writer sends it through the assembler.  The sequences are long:
negate and absolute value four instructions, `i32x4` multiply eleven even
with SSE4.1, floating-point and vector select a branch.  Two-address
conversion runs after allocation with no tie hint, which leaves copies.
Calls adjust rsp around each call with stack arguments; block copies over
128 bytes are `rep movsb`.

**The optimizer knows little about C++ memory.**  The C++ builder gives VIR
no alias tags (only C sets them), nothing produces the pure and const call
flags, and nothing reads `restrict`.  Slot promotion leaves in memory any
field loaded in a block reachable from a landing pad, which is everything
read after a `try` and every inlined cleanup.  On arm64 integer value
numbering is block-local; compares are block-local on both targets.

**Missing general forms** (table in 11, corrected by 12): conditional
constant propagation, partial redundancy and loads at joins, store sinking
out of loops, unswitching, loop idioms, tail merging, switch trees and bit
tests (a non-dense switch is a linear chain, now confirmed for C++),
interprocedural attributes and dead arguments, devirtualization.  The
vectorizer is 128-bit, with integer add and subtract reductions only, no
masking, early exits or interleaving.  The induction passes take
up-counting loops only: a down-counting indexed loop gets none of the three.
Inlining counts raw instructions with no call-site terms, and C and C++ use
different inliners.  The simplifier lacks `x - x`, `x ^ x`, `x & x`,
`neg(neg x)` and a select with a constant condition; the peepholes exist in
three unequal sets.

## Compile time

- The allocation check runs on every compile with a dense state of
  (256 + slots) x 4 bytes per block, copied per block and per edge, twice
  with `-g` (10, checked that it runs on every compile; cost not measured).
- Choosing a register asks the target about up to 48 instructions ahead.
- Liveness is computed five times around one allocation.
- Every `simplify` row may report a change for a block with two accesses of
  one field, because an address fold re-splits what numbering merged (11,
  suspected); this would feed the rerun rows of the pass table.
- Slot promotion restarts all fields when one fails.
- In an AVX function each record costs a `malloc`, a copy and a rescan of
  its text; the direct object path cannot encode five record kinds.
- `.debug_info` is written as assembler text and parsed again.

## What was read as a sceptic and found sound

The allocator's assignment, edge moves and parallel-move resolution; the
simplifier's folds, `nsw` handling and forwarding across calls and stores;
slot promotion's escape model; trip-count and wrap arithmetic in the unroll
passes, delete-loops, induction-offsets and the vectorizer's preheader;
volatile handling in every store pass; condition-merge and thread-branches;
constant division's edge cases.  The earlier S5-C1 (thread-branches and
`switch`) is fixed on main by `2b14f71f6d`.

## Order of work, as a proposal

1. The bugs above, 1 to 3 first; each with a test.
2. One selection step on VIR for both targets (multi-use aware folds, flag
   reuse, arm64's `fold` moved out of the record pass).  It removes the
   adjacency state machines and makes arm64's record passes removable.
3. The allocator: loop-weighted eviction, a home register per value, the
   scratch registers given back.
4. C++ alias tags and call attributes into VIR, and promotion past landing
   pads: these unlock passes that exist.
5. x86-64 vector operations as records, not text.
6. Then the missing general forms, switch lowering and the induction passes'
   down-counting shapes first, since ordinary code meets them.
