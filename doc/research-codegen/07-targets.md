# 07: lessons per target: x86-64, arm64, WebAssembly

Main = `92bcfbc932` (2027-01-02). PR = #2406 at `b6cc4b6474`, merge base `4b2da2d274`. Paths are relative to R; `git show COMMIT` gives the
commit bodies quoted. MEASURED = run by me; RECORDED = a commit, document or PR says so; INFERRED = my reading.

## Summary

1. #2406 took arm64 from about 1.40 to 1.16 times clang's instructions on the speed suite at `-O2` (RECORDED). Of its 32 commits 16 are mainly VIR rules, 9 mainly arm64's machine layer or vector interface, 5 tests or macOS, 2 miscompile fixes.
2. In about 7 commits arm64 mainly caught up with what x86-64 had: 8 pass names were switched on by a flag, the lane operations were extracted from wasm's file, `copies_bypass` from x86-64's.
3. One of the two miscompiles is still in main: a vectorized `a*b - c` on arm64 computes `-c - a*b`. MEASURED in `bin/v++` output; main's source has the same lines.
4. Main: 29 of 170 pass rows are flagged for a target; 24 run on x86-64 alone, 1 on wasm alone, 0 on arm64 alone. Several of the 24 are about machine properties arm64 shares (rotate, carry, 128-bit product, lanes).
5. The calling convention is the best documented cost of duplication: 8 miscompile entries blame two classifiers or a convention written twice. #2365 removed the C/C++ split; wasm still has a second classifier, and register assignment is per target.
6. wasm shares VIR and its passes and nothing after: no allocator, frame, block layout or records. It has its own 7,760 lines and goes through text.
7. One machine instruction *description* can serve all three (LLVM does it). One *pipeline* cannot. "Class, width, read/write" alone is too little for arm64's pairs, modifiers and flags.
8. Measured gains support frequency-aware allocation and block placement on x86-64 (22 % and 7 % on zlib, 9 % on SQLite). The allocator reads block frequencies already. I found no measured gain of scheduling on any target.
9. arm64's gains came from vectors, selects, addresses and pairs, not from the allocator.
10. "x86-64 first, arm64 in N6" would freeze arm64 where it is when N3 starts. The PR either lands before, or its 16 VIR commits are written twice.

## 1. PR #2406

State: open draft, CONFLICTING, no review (CodeRabbit skipped it as a draft), +14,831 -2,266 lines. `git merge-tree` against main: 17 conflicts; main is 47 non-merge commits ahead.
Added lines by kind (MEASURED, `git diff --numstat`): tests 7,265, `arch/a64` 2,965, `src/vir` 1,993, `src/codegen` 873, headers 554 (531 removed), documents 510, `vtest` 323, rest 348; `arch/wasm` loses 643.

### Commits

Numbers are `vtest speed -O2` against clang on an M4, instructions, geometric mean, unless named. All RECORDED in the commit.
"Free?" = would a general mechanism have given it (INFERRED). Layers: V = shared VIR pass, L = arm64 lowering, R = records, E = printer/encoder, F = front-end interface.

| # | Commit | What | Gain | Layer | On x86-64 before? | Free? |
|--|--|--|--|--|--|--|
| 1 | `7200211d9f` | speed suite on arm64 macOS | the measure itself | test | yes, suite x86 only | - |
| 2 | `343811a465` | sign of vectorized `a*b-c` | **miscompile** | L | not the bug | typed encoder no; a lane test yes |
| 3 | `77df939858` | order of the log | - | doc | - | - |
| 4 | `c57809d6a4` | `__strcpy_chk` of a literal | Dhrystone 20.1 to 1.4 | V | rule yes, checked name no | one table of library names |
| 5 | `75f71af24f` | d8-d15 across calls, with unwind rows | not given | L R E | no such registers in SysV | one epilogue list |
| 6 | `30a08c5165` | `fmov` constants; small constants in front of loops | 1.40 to 1.38; cycles same | V L | hoisting of large ones shared | a cost for rematerializing |
| 7 | `16f0851a70` | `adcs`, `sbcs` | bignum 2.4 to 1.8, cycles 2.5 to 1.6 | L + flag | yes, `carry-chains` | flags as an operand |
| 8 | `460ca71038` | `ldp`/`stp`, copies by q, vector addresses, fma over its addend | 1.38 (before 7) to 1.33; bignum 1.8 to 1.3 | R L + allocator | copies by xmm yes; pairs none | partly: one address form |
| 9 | `b3e688dfb5` | counters in 64 bits; casts take no register | 1.33 same; PAQ8p 2.1 to 2.0 | V L + 2 flags | yes, all; **moved** to `vir/copies.cpp` | yes |
| 10 | `121c0eabc5` | `fminnm`; `shared-bases` | 1.33 to 1.30; boxes 3.3 to 2.7 | V L | address has all three parts there | address modes as target data |
| 11 | `15f8929df5` | d8-d15 restored from x0 | **miscompile** of #5 | R | - | typed registers in words |
| 12 | `75a0245578` | `slp`, `lane-moves`, `vector-constants`, shuffles | 1.30 to 1.26; boxes 2.7 to 1.4 | L (+551) + flags | yes, **shared by flag** | passes yes, tables no |
| 13 | `2c3f69ea3c` | vector operators as NEON | 1.26 same; boxes 1.50 to 1.40 | F L | yes; x86's class not reused, wasm's **moved** | yes |
| 14 | `4b56179078` | index in each address; one branch a round | 1.26 to 1.25; linpack 1.40 to 1.30 | V L | `address-sink` yes, by flag | address modes as data |
| 15 | `1dd6913d6a` | NEON intrinsics as operators | 1.25 to 1.23; simdjson 2.0 to 1.4 | headers V L | yes, **again** | one intrinsic table |
| 16 | `05dc569eb1` | vectorizer: alias types, more checks, fma sums | 1.23 to 1.21; himeno 2.7 to 1.2 | V | no: both gain | - |
| 17 | `ff69cdb647` | sums of bytes and shorts; four registers | 1.21 to 1.19 | V L | four registers for Zen 5 | tuning row per CPU |
| 18 | `e76da75ad4` | `fcsel`, `tst` | cycles 1.21 to 1.19; perlin 2.3 to 1.2 | V R | `test` yes (`a4874229bd`), **again** | flags in the description |
| 19 | `4b1307f657` | conditional sums as selects | cycles 1.19 to 1.18; ks 1.9 to 1.2 | V | `chained_selects` trait | cost model |
| 20 | `f2c3eaac40` | asm in Apple's dialect | Stockfish links | as | - | - |
| 21 | `c89b16cccd` | an asm that is one instruction is `neon` | Stockfish 41.7 to 26.8 G (clang 25.9) | L as V | `Op::X86` table, **again** | one intrinsic table |
| 22 | `a95a44a696` | `frint` | not given | V L | no | - |
| 23 | `564a9dc902` | binary search as selects; shared compare | MarkovChain 0.175 to 0.043 s; index.cpp 1.16 to 1.14 | V L | no: `binsearch` 61 cycles, clang 21 (x86-tuning) | cost model: the bisection test sits under `!chained_selects` (`if-conversion.cpp:1076`), so it is arm64's |
| 24 | `25ae3d3487` | two shape tests | - | test | - | - |
| 25 | `2a15776988` | zero pages in Mach-O | CPython starts | linker | - | - |
| 26 | `585bbd80cf` | `tbz` reach, flags kept past a store, no needless extensions | CPython 1.092 to 1.075; suite 1.17 to 1.16 | L R V | flags partly | known length of each record |
| 27 | `0bc4d5d9fe` | label table's address in a register | CPython 1.075 to 1.053 | V | one `lea` there, not needed | - |
| 28 | `dfa2a41e49` | sums of byte products; short known loops | QuantizedMatVecInt8 was 9.8; index 1.143 to 1.132 | V L | no: both gain (`pmaddwd`) | - |
| 29 | `c75954f18b` | one load for two from one object | HuffDecode 2.9 to 2.0 | V | no: both gain | - |
| 30 | `92df4d780c` | bit k by shift and `tbz` | Knn 2.3 to 1.9 | V | no (comment: x86 has `bt`) | - |
| 31 | `47653ea63f` | select what is added, not the sum | SudokuSolve2 3.9 to 2.1 | V, arm64 only | "not measured on x86-64" | cost model |
| 32 | `b6cc4b6474` | integer minimum in loops; functions at 16 bytes | Pollard 2.6 to 0.9; index 1.125 to 1.116 | V E | alignment yes | cost model |

### What the table says

- **Shared by a flag**: `slp`, `lane-moves` (3 rows), `vector-constants` (2), `widen-counters`, `common-values`, `carry-chains`, `address-sink`, `redundant-extensions`. Flags alone were not enough: #7 needed 138 lines of lowering, #12 551, and #9 made the suite worse (1.36) until `copies_bypass` moved too.
- **Moved**: `lane-operations.cpp`, 648 lines out of `arch/wasm`, now `codegen/gen/lane-operations.cpp` (666). wasm keeps 124 lines, arm64 adds 314. x86-64's 1,021 plus 433 lines of shuffles stay apart: three classes became "two on a common base, one alone". The shared base asks for instructions by text, `instruction("i8x16", "splat", ...)`, and both targets look the strings up; x86's asks by mnemonic (`x64_operator_named`, 21 calls in its file).
- **Written again**: intrinsics as operations (x86 `Op::X86`, wasm `Op::Wasm`, arm64 `Op::Neon`, each with its own opcode, tables and lowering), and "and sets the flags".
- **arm64 only**: `arm64-asm`, `shared-bases`, `bit-tests`, `hoist-small-constants`, `redundant-extensions-early`, `address-sink-indexes`.
- **Flagged rows**: main 24 x86 alone, 4 x86+wasm, 1 wasm. PR 19 x86 alone, 6 arm64 alone, 5 both, 4 all three, 1 wasm. Still 170 rows; 35 flagged for 29. (MEASURED, `tmp/07-targets/rows.py`.)
- **`TargetTraits`** went from 21 to 35 fields (MEASURED). On main arm64's row is empty: all defaults, `{}`. Five of the 14 new fields are read only by `hoist-loop-constants` and three only by `if-conversion`. Those are costs of one pass, not facts of a processor (INFERRED).
- **Raw words**: eight-digit hex constants in arm64's lowering and records went from 214 to 392 (MEASURED). Both miscompiles are in code that builds such words.

### The two miscompiles

| | Cause | Reach | What would have stopped it |
|--|--|--|--|
| `a*b - c` in lanes (#2) | the addend is negated in a register, then `fmla`/`fmls` is chosen by both signs again | **in main now**: `src/arch/a64/vir/vectors.cpp`, last changed 2026-12-28. `bin/v++ --target=aarch64-linux-gnu -O2` on `o[i]=a[i]*b[i]-c` writes `6ea0fbff` (fneg v31) then `4ea3cc5f` (fmls) MEASURED | run tests of each fused form in lanes; `vir-equiv` runs VIR, not arm64 code |
| d8-d15 in front of a tail call (#11) | records number `sp` 32, the raw `ldp d, d` word took it for a 5-bit field: base `x0`, wrong second register | branch only | registers typed by number space, or a record for the instruction |

The second has a relative in main: `1e545c6333` (2026-12-25) fixed d8-d15 lost in the same copied epilogue, which is written in three places.

### arm64 against x86-64

| Program | arm64 (M4) | x86-64 | Same measure? |
|--|--|--|--|
| LLVM suite `-O2`, instructions | 1.16 | 1.148 | yes, but 1.148 is the recorded limit, not a new run |
| index.cpp, 350 programs | median time 1.08; 47 above 1.5 | median 1.04 under Rosetta; 23 above 1.5 | emulated x86 |
| index.cpp, geometric mean | 1.116 (cycles, commit 32) | 1.13 (time, Ryzen 9700X, `doc/STATUS.md`) | no |
| CPython | 1.053 instructions, 1.04 cycles | 1.04 time | different programs (57, 37) |
| Stockfish 17.1 | 1.03 (NEON) | 1.07 (SSE4.1, Rosetta) | no |

The PR says index.cpp "still trails". By geometric mean it does not. The two measures disagree, so neither should carry a decision.

### Conflicts with main

17: `vir.h`, `lane-operations.h`, sema's `vectors.cpp`, `vectors.h` and `back-end.h`, `function-builder.cpp`, arm64's `memory.cpp` and `inline-assembly.cpp`, `address-sink.cpp`, `sources.cmake`, `src/README.md`, one VIR test, 4 documents, and `codegen/vir/lower-value.cpp`, which main deleted. The hard one is #13: #2365 moved vector code to `codegen/gen/vector-code.cpp` (+795) the same day, and took 4,332 lines of `lower-value.cpp` away.
Not run for the PR: x86-64's run suites on Linux, `cxx-spec`, `wasm-runtime`, and `vir-equiv` for x86-64 on the last commit.

### The cost of bringing one target to another's level

- All 32 commits are dated 2027-01-02, 01:43 to 10:35, so the cost is not calendar time (dates can be from a rebase). It is 2,965 lines for arm64, 2,866 in shared `vir` and `codegen`, 7,265 of tests.
- The first half (1 to 15, catching up) gave 1.40 to 1.23; the second, mostly new rules, 1.23 to 1.16.
- Three commits (#16, #28, #29) change shared rules for every target. The PR has no x86-64 suite number for them.
- Correctness was not free: 2 miscompiles, and `vir-equiv` and `vir-equiv-a64` failed from early on the branch until #29 and #30, while commits 6, 7, 8 and 10 say "Not run: vir-equiv".

## 2. Per target: what paid

### x86-64

| Specific to it | Evidence (RECORDED) |
|--|--|
| Two-address forms | V8, ten files: `cmov` over the operand that dies, copies in front of it 1,366 to 197 in three files, 1.31 to 1.29 of clang (`c3b0ee257b`) |
| Flags | `test` for a masked value: V8 1.37 to 1.36, moves 1.69 to 1.61 (`a4874229bd`); flags of a memory operation (`d0c71cee17`); a counter's step (`edd0aa39e2`) |
| Memory operands | `mulss` from memory without a copy: daxpy 1.35 to 1.01 cycles a round, linpack 1.19 to 1.12 (`cf4010addf`); SkMaskBlurFilter 8 instructions a round (`de99b7c99e`) |
| Addressing | index on the stack itself, with two more rules: durbin 1.36 to 1.00 cycles (`6c6a8d78df`) |
| `add` for `lea`; loop on one line | IntMM 1.39 to 1.01, FloatMM 1.19 to 1.01 (`b116aa634f`); sieve 1.23 to 1.10 (`8ad9c34d91`) |
| Encoding size | push/pop: 5 % less text in V8, same instruction count (`d89955f6ed`) |
| Partial registers | `xor` in front of `setcc`, tuning row `scan_waits_for_destination`: 1 cycle against 0.38 (x86-tuning) |
| Vector width | 512 bits: 3.5 % fewer cycles over 73 programs, `dt` 4 times as fast (x86-tuning) |
| FMA | flops programs 18 to 32 % fewer cycles; the same change's BMI and product rules: nothing measurable (`95badde3ed`) |

Against: `7aea3381ef` removed rules worth at most 0.5 % of CPython. Rules for one program are the normal way this layer grows.

### arm64

| Specific to it | Evidence |
|--|--|
| Register offsets | SQLite: -2.0 % instructions, -1.1 % cycles (`b4bbbbfefa`, November) |
| Extended and shifted operands, `smaddl` | -2.5 % instructions, **cycles +0.1 %** (`68c65cb2c3`) |
| Pairs | with copies and vector addresses 1.38 to 1.33, cycles 1.34 to 1.33 (`460ca71038`) |
| Conditional select | cycles 1.21 to 1.18 over two commits, with instructions nearly still |
| Constants, `adrp` | 1.40 to 1.38; CPython 1.075 to 1.053 for the label table alone |
| Short branches | an asm of unknown size made every `tbz` of its function two instructions (`585bbd80cf`) |

Counts of instructions mislead here: three rows above save instructions and no cycles; selects do the opposite.

MEASURED, `bin/v++` (optimizer-2g, without the PR) and clang 23.1.6 at `-O2`, instructions with `ret` (`tmp/07-targets/p.c`):

| Function | arm64 v++ | clang | x86-64 v++ | clang | wasm32 v++ | clang |
|--|--:|--:|--:|--:|--:|--:|
| two loads, product | 4 | 3 | 3 | 3 | 6 | 6 |
| copy 64 bytes | 17 | 5 | 9 | 9 | 17 | 17 |
| four loads at `p[i+k]` | 14 | 6 | 5 | 7 | 34 | 23 |
| `u8x16` sum | 83 | 2 | 2 | 2 | 326 | 81 |
| rotate by constant | 3 | 2 | 3 | 3 | 8 | 4 |
| bit test | 11 | 8 | 13 | 8 | 18 | 18 |

Wasm is without `-msimd128`. By its text the PR addresses the second, third and fourth rows for arm64 (I had no build of it to check); the rotate (#2275) is not in its list.

### WebAssembly

| Specific to it | Evidence |
|--|--|
| Structured control flow | `vcc` suite at `-O2` 140 to 10 s when a dispatch loop became `block`/`loop` (`3752ab6b84`) |
| Locals, operand stack, offsets | SQLite wasm32 1,710,693 to 1,462,780 bytes, clang 1,082,143 (`05ab06ffa3`) |
| Small copies | Skia `dm` 43 to 38 CPU s, clang 30 (`doc/PLAN-wasm.md`, W13) |
| SIMD operators | `<wasm_simd128.h>`: 5,523 to 719 instructions, clang 680 (`35d23d28ed`) |
| Post-optimizer | `wasm-opt -O2` takes 19 % off ours and 11 % off clang's (1,181,210; 961,866) |

Our code is 1.35 times clang's in size and 1.23 after `wasm-opt`, so the gap is not only in the low end. PLAN-wasm blames the inliner (one Skia object 684 KB against 106).

## 3. Written more than once, shared too early

Lines on main (MEASURED, `wc -l`):

| | arm64 | x86-64 | wasm |
|--|--:|--:|--:|
| `vir/` (lowering) | 5,987 | 12,283 | 7,760 |
| `codegen/` (records, vectors, printer, encoder) | 7,731 | 15,502, of it 4,682 stencils | 1,042 |
| assembler | 7,692 | 11,810 | 3,539 |

Shared: `src/vir` 21,441 and `vir/pass` 56,625, of which the allocator's directory 4,969; `codegen/rec` 718.

| Written two or three times | Evidence |
|--|--|
| Record formats and their clean-ups | `A64Record` and `Record` are both 16 bytes with other meanings. `rec/record.h` still says "x86-64 is the only user so far". arm64's `opt.cpp` has 2,563 lines with liveness, copies, extensions, dead code; x86-64 has `copies`, `effects`, `zero-idiom`, `extensions`. A plan of 2026-11-11 (`a34b7a4910`, OPT2, OPT4) said to extract arm64's; it did not happen |
| Expansion of pseudo-instructions | arm64: once for `-S`, once for `-c` (#2154) |
| Epilogue | three places on arm64; one miscompile |
| Call and invoke result moves | wrong width once on x86-64 (`x64_mov` copies 16 bytes) and once on arm64 (`fmov` of an f32) |
| Vector operators | three classes on main; two and a base in the PR |
| Folding an address, a compare, a load | `folds.cpp` 1,804 lines; `address-folds.cpp` and `compares.cpp` 630; `expression.cpp` 472 |
| Shrink-wrapping | arm64 first, x86-64 later through the same allocator option (`5ca0dd90a1`): sharing that worked |

At least 22 helper names are the same in both native back ends (`switch_lower`, `carry_follows`, `fixed_registers_get`, `constant_materialize`, `stand_in_move`, ...; a name match, so a lower bound).

| Shared, then bent for a target | Evidence |
|--|--|
| The allocator's constraint | flags `OverChoice` for x86's `cmov`, then `OverThird` for `fmla` in the PR |
| `address-sink` | another shape in the PR, `offset_or_index` at 3 places, and a conflict |
| `vectorize` | names x86 operators at 27 places by `x86_operator_code` or `Op::X86`; `load-sink` 3, 8 other files |
| Pointer width | VIR has 64-bit pointers on wasm32: 2 entries in the log |

**Target tests in shared code.** `vir/pass` is clean: `vtest --check layering` refuses a target's name, and 18 places ask `target_traits`. The rest is not: a grep for `target_is_*`, `vir::Target::X` and `f->target` finds 78 in `codegen/vir` and `codegen/gen` and more in `unit-emit`, `function-output`, `debug-unit`, `symbol-access`.
A pass that arm64 could use is often limited by a flag, not by its rule: `rotate-form` waits for one lowering case; `wide-products` is `mul`+`umulh`; `carry-chains` ran on arm64 after 138 lines. Truly x86: `row-offsets`, `scaled-indexes`, `load-sink`, `multiply-steps` (partly), `float-extremes` (`minss` semantics).

## 4. Calling conventions and platforms

| Step | Where on main | Shared? |
|--|--|--|
| Type to register classes, SysV, AAPCS64, Apple, Win64, Win-arm64 | `codegen/gen/passing-rules.cpp`, 762 lines | C, C++, Rust, since #2365 |
| The same for wasm signatures | there, and `arch/wasm/codegen/abi.cpp` (250 lines over C's types), used by `symbol-name.cpp`, inline asm and `calls.cpp` | **two classifiers** |
| Classes to registers and stack | `calling-convention.cpp` of x64 (754) and a64 (705); `wasm/vir/calls.cpp` (1,224) | per target |
| Allocator constraints of every instruction | in the same two files | per target |
| Frames and unwind | `func.cpp`, `darwin.cpp`, `frame-windows.cpp`; x64 `print.cpp`; `platform/win/unwind*.cpp` | per platform |

Entries of `doc/CODEGEN-miscompiles.md` that name the cause: "two classifiers for one ABI, C's and C++'s" at lines 981, 1013, 1031, 1042; "C has its own beside `PassingRules`" at 3378, 3390, 3401; "one classification for C and C++" on wasm at 477. Eight. One more (134): `preserve_none`'s result register written down twice. A further one (3413) is a convention "checked only against itself".
#2365 removes the first cause. It does not remove the second: caller and callee made by the same compiler agree on a wrong rule. The record with an array of no elements (line 3595) was wrong in both front ends. Only objects or signatures from clang catch those.
Windows adds state that the description must carry: unwind codes per prologue instruction, no instruction between the stack restore and `ret` on x64, x18 reserved on arm64, variadic floats in general registers.
`doc/PLAN-win64.md` still speaks of the walker and `LO(classify)`; that code is gone.

## 5. WebAssembly and VIR's low end

Path: VIR passes, `wasm-operators`, then `arch/wasm/vir/function.cpp`, which writes LLVM's text, which `arch/wasm/as` reads (`object_text`; direct objects are open, #2203).

| VIR's low end | wasm |
|--|--|
| Register allocator | not called. A value is a local, or stays on the operand stack (`expression.cpp`); locals are renumbered by use (`locals.cpp`) |
| Block layout, `place-blocks` | replaced by the dominator tree (`control-flow.cpp`, after Ramsey); irreducible code is one loop over a `br_table` |
| Frame | a shadow stack for slots; no callee-saved registers, no spills |
| Block parameters | copies between locals, not coalesced (open, PLAN-wasm) |
| Records and their passes | none: text and a peephole on it (165 lines) |
| Loop passes | `widen-counters` is off; counters of 64 bits over 32-bit addresses cost size (#2204) |

So wasm wants what ends *before* allocation: one-use trees, rematerialization, coalescing, cost by bytes. It does not want what assumes a small register file: `loop_values` and the constant hoisting limits.
LLVM differs: wasm goes through `MachineInstr` with virtual registers, keeps the coalescer (off at `-O1`; "increases code size ... by ~5%"), turns `MachineBlockPlacement` off because it "can generate irreducible control flow", then runs RegStackify, RegColoring, CFGStackify, ExplicitLocals (`work/llvm-project/llvm/lib/Target/WebAssembly/WebAssemblyTargetMachine.cpp:302-377`; `usesPhysRegsForValues` is false).

## 6. External evidence

| Point | Source |
|--|--|
| Compare or arithmetic fuses with the next jump on Zen 5, but not with a RIP-relative memory operand, nor with displacement and immediate together. Limits what memory operands are worth | Agner Fog, microarchitecture.pdf, 25.3 (2026-05-23), https://www.agner.org/optimize/microarchitecture.pdf |
| Writing 8 or 16 bits depends on the old register (AMD, K10 chapter); flags are renamed in groups | same, 20.11, 20.12; also 24.14 on 8 and 16 bits |
| Neoverse N3 fuses CMP/CMN/TST with B.cond, CMP with CSEL or CSET, only when adjacent; `add` with `lsl` up to 4 is 1 cycle, with `lsr`/`asr` 2; some moves cost nothing; 32-byte alignment of targets | Arm 109637 issue 2.0, 4.8, 4.11, 4.12, https://documentation-service.arm.com/static/668b9dab69e89f01e39c4634 |
| Latency tables per instruction and CPU exist as data | https://uops.info/table.html (only the index page was read) |
| LLVM: selection, scheduling, SSA machine passes, allocation, prologue, late passes; targets describe instructions, registers, costs; two-address conversion runs before allocation | https://llvm.org/docs/CodeGenerator.html |
| Cranelift: one e-graph middle end, `lower.isle` per ISA, VCode per ISA, shared allocator (regalloc2) and shared branch and veneer code (`MachBuffer`) | https://bytecodealliance.org/articles/cranelift-progress-2022 , https://cfallin.org/blog/2021/01/22/cranelift-isel-2/ |
| Binaryen: a tree IR, and a Stack IR at the end; its "register allocation" is CoalesceLocals, with ReorderLocals and SimplifyLocals for size | https://github.com/WebAssembly/binaryen |
| V8: the CFG form (Turboshaft) halved compile time against Sea of Nodes; wasm uses it throughout. Engines optimize wasm again | https://v8.dev/blog/leaving-the-sea-of-nodes |

LLVM's split in lines (MEASURED, `wc`, checkout `4dc42a5c4a`, `.cpp`/`.h` + `.td`): shared `lib/CodeGen` with its two selectors 352,869; X86 151,603 + 90,813; AArch64 125,386 + 120,844; WebAssembly 25,916 + 4,949. Sharing the representation does not make targets small. Pairs are a target pass there too: `AArch64LoadStoreOptimizer.cpp`, 3,345 lines (ours in the PR: 259).

## Claims of the proposed plan (`prior/PLAN-codegen-rewrite-proposed.md`)

| Claim | Verdict | Evidence |
|--|--|--|
| arm64, WebAssembly, Windows and LTO can wait until N6 | **PARTLY** | The run suites do not need them, but the representation (N2) and the machine table (N4) would be fixed from x86-64 alone. What arm64 needed and x86-64 had not shown: base+index *or* offset, constants that cost, two results, short branches, `C` inverted after a subtraction. Of 24 x86-only rows many were written so because only x86-64 was measured |
| No new optimization in the old half from N3 on | **PARTLY**: consistent, with a price it does not name | arm64 would stay at its level until N6. Without the PR that is about 1.40, with it 1.16. Bug fixes still go in both halves |
| One table: operation; operands with class, width, read/write | **PARTLY** | see below |
| The open rows of "What the entries ask for" ask for this | **PARTLY** | width, "reads or only keeps", last reader, epilogue as one list: yes. It would not have stopped the `a*b - c` bug nor any ABI entry |
| Better code: first an allocator that splits by block frequency | **PARTLY** | x86-64: supported. But it reads frequencies already (`register-allocation/liveness.cpp:255`, `block-entry.cpp:225`, `stores.cpp:85`), and CA3 was stopped since what is left is "narrow", mostly one function. arm64: not where the gains were |
| ... then scheduling for `-O3` | **NOT SUPPORTED by our numbers** | no measured gain on any target found. arm64: 1.16 instructions, 1.17 cycles, so most of the gap is count. In-order cores were never measured |
| Frame accesses are 1.95 times clang's | CONFIRMED as recorded | `doc/PLAN-codegen-architecture.md:94`, ten V8 files, x86-64 only |
| Text only for `-S` and inline asm | **PARTLY** | wasm makes every object through text today |

**What #2406 says about the order.** If N3 to N6 run as proposed (INFERRED):

| Group | Commits | Fate |
|--|--|--|
| Tests, macOS, documents | 5 (1, 3, 20, 24, 25) | survive unchanged |
| VIR rules | 16 (4, 6, 10, 14, 16-19, 22, 23, 27-32) | code rewritten in N5; the rules and tests are N5's specification. 4, 16, 28, 29 matter for x86-64 itself |
| arm64 machine layer, vector interface | 9 (5, 7, 8, 9, 12, 13, 15, 21, 26) | lowering and records replaced in N6. 13 and 15 survive: they are in `gen` and the headers, which stay. In 9, `copies_bypass` leaves badly typed VIR, which a typed form forbids |
| Fixes | 2 (2, 11) | 2 is needed on main now; 11 goes with 5 |

So about 7 commits survive as code, 16 as rules, and the rest as tests (7,265 lines, half of the PR).
Needed before N3: 2 at once; 1 (the arm64 measure); 13, since it is the `gen` interface that N1 builds on; and a decision on the rest, because after N3 they fall under the freeze.
Against landing it all first: 17 conflicts, x86-64's suites not run, and thresholds set on one M4.

**Does the one representation fit?**

| | Fits | Missing from "class, width, read/write" |
|--|--|--|
| x86-64 | yes | tied operand, commutes, fixed registers, which flags, memory as an operand with its width, encoding classes (high byte, zmm16+) |
| arm64 pairs | with care | two results or two sources, consecutive offsets, a narrower range, volatile. The PR joins after the frame is laid out, since offsets must be final |
| arm64 shifted and extended operands | as operand *modifiers* | kind and amount, allowed amounts, and their latency |
| arm64 flags | as a register class of one | which are written, `C` inverted after a subtraction, `ccmp` reading and writing. One flag reader was the rule until #23 |
| arm64 immediates, branches | as predicates per operand | "encodable" (12 bits, logical, `fmov`) and reach (`tbz` 32 KB) |
| wasm | the **row** (name, types, effect, encoding) yes; the **pipeline** no | there is no class or physical register: operands are implicit on a stack, and nesting must be kept. LLVM shows virtual registers work until stackification |

## Mechanisms and where the boundary belongs

Sel = selection, RA = allocation.

| Mechanism | x86 | arm64 | wasm | Today | Evidence for the place |
|--|--|--|--|--|--|
| Library calls, strings | yes | yes | yes | shared VIR | before Sel (#4 was a missing name) |
| Loop vectorizer, `slp` | yes | yes | simd128 | shared, x86 opcodes inside | before Sel; instruction names out of it |
| Vector operators of the language | yes | yes | yes | 3 classes | before Sel, one plan and a typed query per target |
| Intrinsics | yes | yes | yes | 3 VIR opcodes | before Sel, one table: Stockfish 41.7 to 26.8 G |
| If-conversion | cost | cost | cost | shared, traits | before Sel, costs from the target |
| Conversions that are no instruction | yes | yes | i32 halves | x86; PR: shared | at Sel, as a subregister use, not by breaking types |
| Address forms | b+i*s+d | b+i or b+d | b+const | VIR passes and lowering | query before Sel, match at Sel |
| Sharing of base sums | no | yes | no | PR: VIR | before RA (changes pressure) |
| Load as an operand | yes | no | no | VIR, lowering and records | Sel, and again after RA for reloads |
| Compare and flags | yes | yes | no | each lowering, records | Sel; flags in the table for later passes |
| Carry chains | yes | C inverted | no | shared pass | before Sel, lowered per target |
| Two-address, tied | yes | `fmla`, `bsl`, `movk` | no | allocator flags | before or in RA (LLVM: before) |
| Constants made again | cheap | cost | cheap | hoisting passes, RA | RA with a cost; VIR limits are guesses |
| Splitting by frequency | yes | yes | no | RA | RA, shared by the native targets |
| Block placement | yes | yes | no | VIR `place-blocks` | after the last CFG edit; not for wasm |
| Pairs | no | yes | no | PR: after the frame | after RA and frame; LLVM also suppresses and prepares earlier |
| Prologue, epilogue, unwind | yes | yes | shadow stack | per target, several copies | after RA, one list of records |
| Branch reach | rel8/32 | `tbz`, `b.cond` | no | per target | at encoding, shared (Cranelift) |
| Alignment, `lea`/`add`, zero idioms | yes | 16 bytes | no | records | after RA, per CPU |
| Stack trees, structure, locals | no | no | yes | `arch/wasm` | in place of RA |
| Convention, classes | yes | yes | yes | `passing-rules`, and wasm's own | before Sel, one place |
| Convention, registers | yes | yes | no | two files | at Sel, as data |

## What this implies

1. The sign fix of `343811a465` (5 lines in `vectors.cpp`) should go to main by itself, now.
2. Decide #2406 before any freeze. Its tests and rules are worth keeping in every scenario.
3. Design the machine table against arm64 from the start: pairs, modifiers, flags, encodable immediates and reach are the cases x86-64 does not show.
4. Let the table describe wasm's instructions, and let wasm leave the common path before allocation.
5. Ask targets typed questions about address forms, immediates and costs. Of the 14 fields the PR adds, 8 serve two passes.
6. One intrinsic mechanism and one vector-operator plan for three targets, by enum and not by text.
7. No raw instruction words outside one typed encoder: both miscompiles are in code that builds them.
8. Conventions: one classifier (wasm's second one too), register assignment as data, and tests against clang's objects or signatures.
9. Put block placement beside allocation in the order for better code. Ask for a measurement before scheduling.
10. Measure rules for every target when they are written: three of the PR's commits change x86-64's code too, and #31 was never tried there.

## Gaps and doubts

- No arm64 hardware here: every arm64 speed number is from the PR, on one M4, by the one who made the change. The counts in section 2 are static.
- The 1.40 start is #6's; the PR gives no suite number for main. Rounding to 0.01 to 0.02 and noise of 0.05 in cycles (`75a0245578`) are as large as many single steps.
- "Free?" and the sorting of commits into groups are my judgement; several commits touch three layers.
- `bin/v++` is from optimizer-2g and lacks #2365. For the sign bug main's source was compared, no build of main was run, and the bytes were decoded by hand.
- Zen's partial-register text is from Agner's K10 chapter; I did not find the same paragraph for Zen 5. Apple's guide and Intel's were not read.
- No wasm speed comparison beyond Skia's `dm` was found, nor an engine-side measurement of locals or nesting.
- The November numbers (SQLite on arm64) predate today's passes.
- PLAN-codegen-architecture's "23 passes in x86-64 rows only" was counted at another commit; today it is 24 rows.
