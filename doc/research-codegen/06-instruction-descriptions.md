# 06: How instructions are described, and where text decides

Trees: **main** = 92bcfbc932 (2027-01-02), unless **#2406** (b6cc4b6474, not merged) is named.  Binary for every
cost: `v++` of branch claude/optimizer-2g-efa990 (2410c1f28f, 2027-01-02), ahead of main in compile speed, without #2365.
Costs are `perf stat/record -e instructions:u`; a share comes from sampled stacks and is good to about ±10 % of itself.

## Summary
1. String comparison in codegen costs little: libc's strcmp and strncmp are 0.1-0.4 % on x86-64.  The reason to remove it is correctness, not speed.
2. *Making and parsing machine text* does cost.  It is in the normal `-c` path of all three targets, not only for inline asm.
3. **arm64 Linux makes its whole object from printed text by default**, because unwind tables force it (`unit-emit.cpp:715`).
   At -O0 the direct path gives byte-identical `.text` for 15 % fewer instructions (2.80 against 3.29 G, SQLite).
4. x86-64 sends 12-13 % of its instructions through the text parser (22 % in an AVX2 file), at about 5 times a record's cost.
5. x86-64's vector instructions have no typed identity: the code of `vir::Op::X86` is a row of a name list, and folds,
   commutation, AVX forms and moves are decided by comparing mnemonics, in about 100 lines.
6. arm64's vector and FP instructions are hex words (149 distinct on main, 275 in #2406).  No strings, but also no operands:
   clean-ups decode the word again, which gave two bugs fixed in #2406.
7. One x86-64 ALU instruction (`andn`) is named in 10 places of 8 files, plus the assembler's row, a feature and tests.
8. Library functions are found by name in **more than three places**: 3 shared tables behind one function, and 5 other sites.
9. In prior art, generated or constexpr tables are paired with an *independent* check (Cranelift against Capstone and XED).
   Vendor data gives encodings and operands, but not which folds are safe.
10. Evidence favours a typed table in the tree, read by every consumer; whether rows are C++ or generated matters less.

## 1. Audit: where text or a name decides
MEASURED on main: `grep -rnE 'strn?cmp\(|memcmp\(|string_view|identifier_is\(|identifier_equal|starts_with\(|ends_with\('` over
`src/codegen src/vir src/arch/*/codegen src/arch/*/vir src/obj`, `*.cpp *.cppm *.h`, without comment lines and includes:
**371 lines in 57 files**.  They include declarations and a few comparisons of bytes that are no names, so they are an upper
bound of sites.  Classified per file (by reading the large ones):

| Class | Lines | Where | Verdict |
|---|--:|---|---|
| x86-64: mnemonic decides semantics or form | 102 | `x64/codegen/simd.cpp` 67, `x64/vir/{folds 9,moves 7,instructions 9}.cpp`, `print.cpp` 3, `builtin-code.cpp` 3, `vex.cpp` 2, `loop-alignment.cpp` 1, `function.cpp` 1 | avoidable, but for the lookup of a builtin's name in simd.cpp |
| wasm: name or printed line decides | 57 | `wasm/vir/{operators 25,peephole 18,locals 4,instructions 3,simd 1}.cpp`, `wasm_lowering.cppm` 4, `wasm/codegen/lane-operations.cpp` 2 | avoidable, hot |
| Library and symbol names | 48 | `codegen/vir/simplify.cpp` 11, `identifier-equal.h` 6, `symbol-name.cpp` 5, 4 files of `vir/pass`, `wasm/vir/{calls 19,function 3}.cpp` | ask once per symbol, avoidable afterwards |
| Object, sections, debug, link | 40 | `function-output.cpp` 12, `link-exports.cpp` 8, `link-unit.cpp` 4, ... | symbol tables need it; section text and visibility as strings are avoidable |
| arm64 | 38 | `darwin.cpp` 32 (printed ELF dialect to Apple's), `opt.cpp` 4 (records, not names), 2 others | a printer's boundary |
| Inline asm | 24 | `assembly-code.cpp` 9, `asm-constraints.cpp` 9, 4 others | input boundary, needed |
| Text VIR, dumps, pass names, test interpreter | 52 | `vir/interpret.cpp` 26, `pass-table.cpp` 9, `vir/parse.cpp` 6, ... | cold; `build-attempt.cpp:545,572` look up a pass row by name, avoidable |
| Bytes of constants and other | 10 | `vir/pass/simplify.cpp` 5, ... | not names |

### 1a. x86-64
- `Op::X86` carries an index into `x64_x86_operators[]`, a `const char *` list of about 210 mnemonics (`simd.cpp:699-756`), or a
  row of the builtin table.  Consumers ask `x64_x86_code_mnemonic(code)` (26 lines name it) and compare:
  commutes? `folds.cpp:298`; broadcasts? `:317-320`; "mov"/"cvt" prefixes `:450`; ends in `ss`/`sd` `moves.cpp:185`;
  `pand` to `pandq` `moves.cpp:209-228`; shifts with an immediate `simd.cpp:801`; `instructions.cpp:2011-2146`.
- Text made, then parsed, for `-c`:
  - 37 of the 110 record operations are *printer-only* (`Fcmp`, `Cvti2f`, `Cmpm`, `Testm`, `Alum`, `Rmw`, `Bswap`, `Prologue`, ...).
  - With AVX every record that touches an xmm register is printed (`print.cpp:1427`).  `vex.cpp` then reads the line again and adds `v`
    if the mnemonic is in `src/include/arch/x64/vexforms.h` (262 lines).
  - Records above 16 bytes (ymm, zmm) are refused by `obj.cpp`, so they are text.
  - `print.cpp:1123-1151` searches raw text for `"%rbx"` and its like to decide where the frame is made.
- Also *structured* records build a name: `x64_encode_instruction` (`obj.cpp`) makes mnemonic + suffix, and `as::x64_insn` finds it
  through 16 families of string tables (`as/asm.cpp:1578`).  `X64OpAndn` is encoded by `mn = "andn"` (`obj.cpp:607`).

### 1b. arm64
Records are encoded from an enum, without names.  But `unit-emit.cpp:710-719` sets `object_text` for wasm, for `-g` off x86-64, for
**unwind tables off x86-64**, and for Windows on arm64.  Unwind tables are on by default, so Linux objects go record, text, parser, word.
The same lines are in #2406.  No document found says that this is the default case (`doc/PLAN-wasm.md:71` names it for wasm only).

### 1c. wasm
Everything is text.  The peephole compares the last printed line (`peephole.cpp:42-155`, `locals.cpp:44-165`), and lane operators are
combined by splitting names such as `i8x16.` and `extend_low_` (`operators.cpp:43-363`).

### 1d. Library functions
`vir::library_function_find` (`memory-calls.cpp:310`) scans 16 names, then `math_function_find` (`math-calls.cpp:231`), then
`rounding_function_find` (`const-calls.cpp:339`), each linearly.  Its answer is not stored on the symbol.  Apart from it:
`codegen/vir/simplify.cpp:48-156` (`__builtin_` prefix, `powi`, `memcmp` twice), `:176-178` (`strlen`, `strcmp`, `memchr`, ...),
`:336-384` (`memset`, `memcpy`, `__*_chk`); the setjmp family in `identifier-equal.h:47`, `symbol-name.cpp:273` and wasm `calls.cpp:595`;
and wasm's own list of 11 math names (`calls.cpp:864-889`), which repeats `math-calls`' knowledge.

## 2. What it costs (MEASURED)
SQLite = sqlite3.c 3.50.4, one file.

| Input | Total | Measurement |
|---|--:|---|
| arm64 SQLite -O0, default | 3.291 G | text path |
| the same, `-fno-asynchronous-unwind-tables -fno-unwind-tables` | 2.796 G | direct path; `.text` identical (929,164 bytes) |
| arm64 SQLite -O2, default / without unwind tables | 14.437 / 13.915 G | -3.6 %; code differs (frames), so not a pure comparison |
| x86-64 SQLite -O0 | 3.454 G | object from chunks 6.5 %, of which text 3.7 %; lowering 18.4 % |
| x86-64 SQLite -O2 | 15.72 G | object 1.55 %, of which text 0.76 %; lowering 5.3 % |
| x86-64 Stockfish, 23 files, AVX2 -O2 | 66.46 G | object 0.43 % = 0.29 G, of which text 0.36 % = 0.24 G |
| wasm32 SQLite -O0 | 3.43 G | assembling its text 18.7 %; formatting it 5.4 % |
| wasm32 SQLite -O2 | 14.3 G | assembling its text 5.1 %; formatting it 0.84 % |

The arm64 -O0 difference (0.495 G, 15 %) also holds the making of `.eh_frame`, which the fast run does not make.  x86-64 makes its
own directly (`codegen/debug-frame.cpp`), so a direct path for arm64 has a pattern to follow.

Instructions through the text parser, counted with breakpoints on `x64_as_instruction_assemble` (x86-64):

| Input | Through text | All | Share |
|---|--:|--:|--:|
| Stockfish nnue/network.cpp AVX2 -O2 | 2,240 | ~10,260 | 22 % |
| Stockfish search.cpp AVX2 -O2 | 2,557 | ~19,990 | 13 % |
| SQLite -O2 | 30,087 | ~254,600 | 12 % |
| SQLite -O0 | 27,505 | ~217,900 | 13 % |

One instruction at SQLite -O0 costs about 2,510 through text (printing not counted) and 495 through a record: about 5 times.  Few of the
text lines are the user's inline asm; most are the compiler's own (`pxor`, `pshufd`, compares with memory, prologues).

**Against the obvious conclusion:** for x86-64 at -O2, removing all text saves at most about 0.4-0.8 %.  At -O2 the time is in VIR
(79 % of SQLite).  The gain is large only at -O0, on wasm, and on arm64, where one missing feature (direct unwind tables) causes it.

## 3. How one instruction is described today

| To add one | x86-64 | arm64 | wasm |
|---|---|---|---|
| Example | `andn`, 95badde3ed (2026-12-27) | `smulh` record (main); `frint*`, a95a44a696 (#2406) | SIMD operators, 35d23d28ed (2026-12-28) |
| Places in codegen | 10 in 8 files | 9 in 5 files; a word: two arrays and `clears_above` | name in the lowering and in `operators.cpp` |
| Identity | enum, or mnemonic string for vectors | enum, or 32-bit word | string |
| Reads and writes | `effects.cpp:226` (descriptor) + about 20 special cases | three switches, `opt.cpp:95,1272,1532` | `vector-operators.h` letters |
| Control flow | a second table, `effects.cpp:475` | `unreachable.cpp` | none needed |
| Printed by | case in `print.cpp:2154` | name table `print.cpp:184`; words as `.inst 0x...` (`:747`) | is the text |
| Encoded by | allowed list `obj.cpp:91`, name `:607` | case `obj.cpp:318` | `wasm/as/instructions.inc`, 553 lines |
| Assembler's own row | `as/gpr.cpp:1251` | `a64/as/enc.cpp`, separate | the same row |
| Also named in | `copies.cpp:82`, `extensions.cpp:39`, `folds.cpp:1657`, lowering | | `calls.cpp` for math |
| Latency | no table per instruction found | none found | not relevant |

A new *VIR* operation costs more than the machine part: a95a44a696 changed 22 files, among them `vir.h`, `opcode-table.h`, `parse.cpp`,
`interpret.cpp`, the specification, the manual and tests.

### Facts stated twice, and what came of it

| Fact and its copies | Result | Source |
|---|---|---|
| arm64 pseudo-instructions expanded in `print.cpp` and `obj.cpp` | `-S` and `-c` can differ; open | issue #2154; `DECISIONS.md:20` "partly" |
| The epilogue, three times (copy, printer, writer) | caller's d8-d15 changed | `CODEGEN-miscompiles.md`, 2026-12-25 |
| Which mnemonics have a VEX form, in a list beside the encoder | `cmpss`/`cmpsd` missing: predicate lost its high bits | the same, 2026-12-29 |
| What can lower to no instruction, listed by hand in `folds.cpp` | a load that never happens (PostgreSQL) | the same, 2026-12-29 |
| Operand class and width known from the mnemonic only | `%sil` taken as `%dh`; 120 wrong lines accepted | the same, 2026-12-26 |
| Registers in an arm64 word, decoded by masks (`opt.cpp:1344`) | option bits read as a register: needless frames | 460ca71038 (#2406) |
| sp is 32 in a record, 31 in a word | sp put unmasked in a raw `ldp`: base x0 | 15f8929df5 (#2406) |
| wasm's own list of math names | the program's own `floor` replaced under `-fno-builtin-floor` | `CODEGEN-miscompiles.md`, 2026-12-28 |

`CODEGEN-miscompiles.md` already asks for this structure in its rows 62, 64, 66 and 70: operand class and width per form, two answers
for "reads" and "keeps of its result", one question for "reads the value", and an encoding named where only one can hold the operand.
Only the first is partly done (EVEX).  A script found no x86-64 record without a descriptor or flow row: those two tables are complete.

## 4. Size

| Lines on main (`wc -l`) | x86-64 | arm64 | wasm |
|---|--:|--:|--:|
| codegen + vir | 15,502 + 12,283 | 7,731 + 5,987 | 1,042 + 7,760 |
| record printer | 2,622 | 802 | (lowering) |
| record encoder | 675 | 1,116 | (assembler) |
| effects or clean-ups | 490 | 2,563 | |
| assembler | ~11,800 | ~7,630 and system registers | ~3,250 |
| generated | `x86-stencils.h` 4,682, its names 1,992 | | |

So x86-64 has two encoders in practice: a small record encoder in front of an 11,800-line assembler that it calls by name.

## 5. Prior art

| System | Source of truth | Generated | Checked by | Licence |
|---|---|---|---|---|
| LLVM TableGen | `.td`: X86 90,813 lines (41,617 scheduling), AArch64 120,844 (57,447) | X86 62 MB, AArch64 75 MB of `.inc`; the tool is 79,325 lines | assembler tests, round trips | Apache-2.0 with exception |
| GCC | `.md`: i386 3.37 MB, aarch64 1.93 MB (GitHub mirror, 2027-01-02) | recognizer, emitter, splitter | test suite | GPL: not usable as data here |
| Cranelift assembler-x64 | Rust DSL, 34 files, 151 KB: `inst("add", fmt("MR64", [rw(rm64), r(r64)]), rex(0x1).w().r(), _64b)` | instruction enum, typed constructors, encoder, printer | fuzzing: encode, disassemble with Capstone, compare text; XED for APX | Apache-2.0 |
| Cranelift ISLE | `inst.isle` + `lower.isle`: x64 515 KB, aarch64 385 KB | selector | separate from encodings | Apache-2.0 |
| Go | `*Ops.go`, `*.rules`: AMD64 rules 140 KB + SIMD 391 KB | opcodes and rewrites, checked in | a test fails if the output is stale | not checked |
| JSC Air | `AirOpcode.opcodes`: `Add32 U:G:32, U:G:32, ZD:G:32` and its forms | (a Ruby script; not read) | not checked | not checked |
| AsmJit | `isa_x86.json` 505 KB, `isa_aarch64.json` 492 KB | C++ tables, by JavaScript | not checked | Zlib; older asmdb says public domain |
| Intel XED | `xed-isa.txt` 448 KB and others | C tables, by Python | Intel's own | Apache-2.0 |
| uops.info | operands from XED, latency measured on hardware | | measurement | **no licence stated** on its XML page |
| Arm AARCHMRS | `Instructions.json` (A64, A32, T32) | nothing by itself | Arm's own | package named BSD; its notice was not read |
| WebAssembly | SpecTec grammar in the specification's repository | | reference tests | not clear |
| FTLC 0.6.2 | typed inline functions: `x64_asm.h` 605 lines, `a64_asm.h` 383, `neon_form.h` 176 | nothing | its tests; a move checker | MIT |

- JSC's and Cranelift's rows both put **use, def and width on each operand**.  JSC also says that the upper half is zeroed (`ZD`).
  That is the fact behind several entries of vroom's list.
- TableGen's *running time* is small: 96 s of 8,344 s summed over the jobs in `work/llvm-build`'s `.ninja_log` is for `.inc` files, at
  most 2.9 s each (each file is logged under two names, so the real sum may be half).  Complaints are about Debug builds of the tool
  (over 10 minutes, llvm-dev 2019) and about waiting 20 s for the tool on a 192-CPU build
  ([Discourse 68037](https://discourse.llvm.org/t/issues-in-llvm-tblgen-high-parallelized-build/68037)).
- FTLC is the evidence against a large system: about 1,200 lines of typed encoders.  It has no `-S` and keeps strings to inline asm
  (`att_asm.cpp`, 2,037 lines).
- Sources: [Cranelift rows](https://docs.wasmtime.dev/api/src/cranelift_assembler_x64_meta/instructions/add.rs.html),
  [its fuzzing](https://docs.rs/crate/cranelift-assembler-x64/latest/source/src/fuzz.rs),
  [Go](https://raw.githubusercontent.com/golang/go/master/src/cmd/compile/internal/ssa/_gen/README),
  [JSC](https://raw.githubusercontent.com/WebKit/WebKit/main/Source/JavaScriptCore/b3/air/AirOpcode.opcodes),
  [uops.info](https://uops.info/xml.html), [AARCHMRS mirror](https://kernel.googlesource.com/pub/scm/linux/kernel/git/maz/AARCHMRS/).

## 6. Three ways for vroom
Small test, MEASURED 2027-01-02 in `build/research/tmp/06/t_*.cpp`: a made-up table of 4,000 rows, `-std=c++20 -O2 -c`, G instructions.
The compiler's start with an enum of 4,000 is 0.41 (clang) and 0.34 (g++).

| One translation unit | clang++ | g++ | v++ |
|---|--:|--:|--:|
| constexpr table | 2.48 | 1.58 | 1.04 |
| + a `consteval` check of every row | 3.71 | 2.95 | 2.22 |
| + 300 uses of a builder typed from its row (`emit<Op::X>(...)`) | 4.70 | 10.27 | 2.50 |
| 4,000 generated typed functions, no table, 300 uses | 2.43 | 8.53 | not run |
| + 10 compile-time lookups by name in the checked table | 15.38 | 8.43 | 10.84 |

The largest is about one second of CPU.  A wrong operand class is a compile error ("no matching function for call to 'emit'").  The
cost is paid in each unit that includes the table, so a header with the table is worse than a module or a header of declarations.

Encoding speed, `tmp/06/enc.cpp`: 16 operations, 4,096 random records, repeated.  One toy, so only the order of size counts.

| Encoder | Instructions each | Cycles each |
|---|--:|--:|
| one loop over table rows | 61 | 10 |
| a specialised case per operation | 48 | 37 (the random order mispredicts the switch) |
| row found by `strcmp` | 286 | 94 |

vroom's 495 per record is far above all of them, so the encoder's form is not the limit; the work around it is.

| | constexpr C++ rows | generator over a data file | vendor data |
|---|---|---|---|
| Typed builders | yes, shown above | yes | only through a generator |
| Errors found | by the compiler (`static_assert`) | by the generator, and `vtest --gen NAME --check` | by the generator |
| In the project's rules | fits (constexpr arrays instead of `.inc`) | fits if its output is checked in; precedent: stencils, features | the licence has to be read for each source |
| Build cost | rows in every including unit | none for the data; its output costs the same | the same |
| Has read/write, widths, flags | as written | as written | XED and AsmJit: yes; Arm: encodings, operands to be derived |
| Lacks | independent truth | independent truth | vroom's facts: may fold, no-instruction, pure, pseudo-operations |
| Best evidence | Cranelift's rows, FTLC's size | Go, LLVM | AsmJit, XED |

**What the evidence favours:** typed rows in the tree, written by hand for what vroom emits, with vendor data or a disassembler as
the *independent check* and not as the source.  A generator is worth it where rows come in the thousands (x86 vector forms).

## 7. One table for allocator, clean-ups, encoder and -S: how far

| Consumer | Needs, which others do not |
|---|---|
| Allocator | operand class, ties, fixed and clobbered registers, which operand may be memory |
| Clean-ups | flags read and written, memory, purity, traps, control flow, width written and whether the rest is cleared |
| Encoder | opcode, prefixes, field of each operand, size limits, relocation kind, choice among forms |
| -S | mnemonic, suffix, operand order, aliases |
| Lowering | CPU feature, commutes, latency if there is scheduling |

| Target | Distance |
|---|---|
| x86-64 | The descriptor has reads, writes, implicit registers and purity for 110 of 110 integer and scalar records.  It lacks class, width, encoding and mnemonic.  **Vector operations are outside it**, known by name only. |
| arm64 | No descriptor: roles are switches.  Words (most FP and NEON) have no description at all.  Encodings are typed by enum, without strings. |
| wasm | Nearest for encoding (one row per instruction).  Furthest for the rest: no record exists, so there is nothing a clean-up could read. |

## Claims of the proposed plan

| Claim (`prior/PLAN-codegen-rewrite-proposed.md`) | Verdict | Evidence |
|---|---|---|
| Library functions are found by comparing names "in three places" (line 64) | **PARTLY** | three tables behind `library_function_find`, and at least 5 more groups of sites (1d) |
| Writing the object costs 0.27 G, 0.16 of it "assembling text" (line 36) | **CONFIRMED in kind** | mine, by sampling on 23 files: 0.29 G, and 0.24 G in the text path with its directives; about 0.09 G is machine instructions and 0.07 G directives.  The boundary of "text" differs, so 0.16 is plausible |
| Text is then only for `-S` and inline asm (line 130) | not so today | 12-22 % of x86-64's instructions, all of wasm, all of arm64 Linux by default |
| One table that allocator, clean-ups, encoder and `-S` read | far on all three | section 7; the plan does not mention vector operations known by name, arm64's words or arm64's text path |
| Savings from it at -O2 | small | at most 0.24 G of 66.5 G on Stockfish |

## What this implies
1. Argue for instruction descriptions with miscompiles and with maintenance, not with -O2 compile time (sections 2 and 3).
2. arm64's direct unwind tables are separate work, worth up to 15 % at -O0, and need no rewrite (1b, section 2).
3. The same holds for the 37 printer-only x86-64 records and for AVX records: they can become direct one at a time.
4. The largest gap is the identity of x86-64's vector operations: an enum instead of a mnemonic removes most of the 102 lines.
5. arm64 has shown that removing strings is not enough: an opaque word caused bugs as a name did.  Operands must stay visible.
6. A row should say, for each operand: class, width, read or written, and what happens to the rest of the register.
7. "May be no instruction" and "reads the value last" are answers of the lowering; no vendor table has them.
8. Any table needs a check that does not share its source (disassembler, XED, AARCHMRS).  No test may run clang, so the expected
   bytes must be checked in.
9. A library function's identity can be settled once per symbol, which also ends wasm's second list.
10. wasm needs a record before a shared table can help its clean-ups; its text costs 24 % at -O0.

## Gaps and doubts
- All costs are from the optimizer-2g binary, not main.  The conditions for the text path were read in main and in #2406.
- The classes in section 1 are per file, not per line; a file's lines can belong to two classes.
- The share of text on Stockfish rests on few samples (0.36 % of 16,599, about 60), so 0.24 G is ±13 % or more.
- arm64 for Apple's systems was not measured (the preprocessed input is Linux's).  By the same condition it also goes through text
  when unwind tables are on, and then through `darwin.cpp`.
- Why arm64 -O2 code differs with unwind tables: `a64/vir/function.cpp:366,443` and `func.cpp:686` ask `options->cfi`.  Not studied.
- Not read: AARCHMRS's licence notice, V8's assemblers, JSC's offlineasm, GCC's generators, JSC's opcode generator.  GCC's
  licence and "what is generated" are from general knowledge, as are the LLVM row's tests.
- The compile-time test uses made-up rows; real rows with many forms per instruction will cost more.
- No tests were run, and nothing in the repository was changed outside `build/research`.
