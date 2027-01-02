# 05. Miscompiles of the code generator, and what types would have stopped

Summary
1. All 263 dated entries of the log were read and placed. **57 (21.7 %) are codegen in the strict sense** (VIR and behind it); with the lowering to VIR 146 (55.5 %). The front end has 112 (42.6 %).
2. PR #2406 adds 2, both strict and both arm64; it is not on main.
3. Causes are spread thin: 13 classes, the largest (width or extension; encoding) have 8 of 57 each.
4. Only **2 of 57** would have failed to compile with a type I can write (57, 240: a register move that knows its width). 30 would have been stopped by one accessor, table or constructor in place of hand-written copies, 11 by a checker rule, 8 by equivalence or random testing, 6 only by a test.
5. Index types for value, block and slot would have stopped **none** of the 57: no entry is one kind of index used for another.
6. The proposed plan's design clearly stops 8 of 57 (14 %), and may stop 11 more; 38 (67 %) are untouched. Its claim about the open rows is WRONG: 5 of 27 clearly, 3 more partly.
7. Most of these bugs sit where no checker looks: behind the allocator, in selection and records. VIR's checks end before that.
8. The log is not complete: it starts 2026-12-24. At least 10 commits of earlier or unlogged wrong-code fixes were found.
9. Prior art agrees: typed ids are cheap and wide-spread, but the serious bugs of Cranelift were wrong widths in rules, in a typed language. Checkers and validation found them.
10. Typed views are not free for us: the same machine code with clang, but with v++ 27 instructions in place of 21, and 83 % more compile work (a synthetic file).

Marks: MEASURED (run by me, 2027-01-02, main 92bcfbc932 unless said), RECORDED (a document, commit or paper says so), INFERRED (my judgement).
"#N" without "PR" or "issue" is the row in [05-miscompiles-table.md](05-miscompiles-table.md), which has every entry. Scripts: `tmp/05-miscompiles/build.py`.

## A. Where the miscompiles came from

`doc/CODEGEN-miscompiles.md` has 3,620 lines and 263 dated entries (MEASURED). **Codegen, strict**: the fix was made in VIR's definition, a VIR pass or
analysis, selection, allocation and frame, machine records, or encoding and object emission. **Lowering** is the step that builds VIR from the
typed tree, including which registers a call's arguments get. Origin is where the fix was made, not the title (INFERRED, by reading each entry).

| Origin | Entries | Share |
|---|---:|---:|
| front end (parser, sema, constants, C's pass) | 112 | 42.6 % |
| lowering to VIR | 89 | 33.8 % |
| VIR pass or analysis | 23 | 8.7 % |
| selection, target lowering | 16 | 6.1 % |
| encoding, object, assembler | 9 | 3.4 % |
| allocation, frame | 5 | 1.9 % |
| machine records, peepholes | 4 | 1.5 % |
| linker | 3 | 1.1 % |
| library, driver | 2 | 0.8 % |
| **strict codegen** | **57** | **21.7 %** |
| **with lowering** | **146** | **55.5 %** |

- 6 of the 57 (64, 72, 73, 145, 148, 202) concern only assembly that a user wrote. Without them: 51.
- 9 of the 57 were never on main, by their own text (20, 122, 124, 129, 139, 166, 168, 173, 174): reviews and random programs stopped them.
- Of the 89 in lowering, 31 are Rust's and 15 are calling conventions. Several say that C and C++ each had their own classifier (76, 79, 80, 221).
  PR #2365 has since given C the common builder (RECORDED, b4baffa1e2), so part of that class is already gone without a rewrite.
- Hard to place: 43, 69, 78, 130, 138, 223, 232, 256 (front end and something behind it); 201; 128; 210. 41 and 218 are one fault logged twice.
  Moving all eight mixed front-end ones to codegen would give 65 of 263 (24.7 %).

Target and level of the 57 (MEASURED from the table): x86-64 alone 25 (6 of them assembler text), both x86-64 and arm64 8, every target 11, WebAssembly 7, arm64 alone 6.
17 occur at every level; 39 need `-O1` or more; 1 is `-O0` only. arm64's low number is weak evidence of quality: it is run less, and PR #2406 found two more in one branch.

**PR #2406** (b6cc4b6474): (P1) d8-d15 restored from `x0` before a tail call, 15f8929df5; (P2) a vectorized `a * b - c` negated, 343811a465. P1 is the best case for types in the whole record, see B.

**Completeness.** 682 non-merge commits touch `src/vir`, `src/codegen`, `src/arch` since 2026-12-24, and 1,291 before (MEASURED, `git log`).
The log says of itself that earlier bugs are in it only if a document described them; it has one (#179).

| Missing from the log | Evidence (RECORDED, commit text) |
|---|---|
| Two vectorizer bugs: two symbols taken for distinct storage; a signed trip count wraps | ab759ca8e3 |
| Vectorizer: state on entry | 0e8789b8d0 |
| Vector from floats: lanes 1 to 7 zero | 1a8639b60a |
| Both halves of a ymm stored at one offset | b186698071 |
| 32-byte float compares with the wrong predicate | 097f259198 |
| Every scalar on the stack read one slot | 802f3e1370 |
| Since 12-24: a scalar load lost before an fma (named only inside #39) | 4bc5ffb3e8 |
| Since 12-24: asm operand in x29/x30 overwrote the frame pointer | f367cbf23e |
| Since 12-24: a pass lost a switch's case list (not reachable from source) | 2b14f71f6d |
| Since 12-24: a pass read stale analyses (only slower) | 2146d27afa |

17 commits before 12-24 match "miscompil" or "wrong …"; I read those and the 172 since that matched keywords, not all 1,973. So 57 is a lower bound.
Open wrong-behaviour issues of code generation: #1999 (`-mstrict-align`), #2033, #2113, #1950, #1863 (`gh issue list`, label "area: code generation", 78 issues in all).

## B. Causes of the 57

| Cause | n | Share | Rows |
|---|---:|---:|---|
| width, extension, lane width | 8 | 14 % | 57 107 109 168 216 229 240 260 |
| encoding, operand class, field too small | 8 | 14 % | 64 72 73 145 148 202 220 244 |
| who reads this register last, or at all | 6 | 11 % | 27 38 39 56 122 249 |
| memory: alias, provenance, purity, alignment | 6 | 11 % | 139 166 174 193 227 255 |
| operand index, layout of a list | 4 | 7 % | 1 125 230 257 |
| register convention, save and restore | 4 | 7 % | 5 119 179 190 |
| control flow, epilogue, unwinding | 4 | 7 % | 123 124 127 128 |
| property of a symbol or inlining | 3 | 5 % | 4 11 231 |
| stale position, decision made too early | 3 | 5 % | 6 129 250 |
| loop or renaming logic | 3 | 5 % | 26 108 173 |
| library name taken for a builtin, its type | 3 | 5 % | 37 217 222 |
| what an operation means (NaN, exceptions, lanes) | 3 | 5 % | 195 219 253 |
| slot layout, lifetime | 2 | 4 % | 20 210 |

No entry has flags clobbered, signedness or block parameters as its *main* cause by this division; 125 and 249 come nearest. Poison has none: VIR has little of it.
In the strict rows a whole class is one sentence: **a fact was worked out a second time, by hand, from something that did not say it.**

| Found by | n |
|---|---:|
| review or reading | 20 |
| a real project | 12 |
| random programs | 8 |
| own suites, and `vir-equiv` | 8 |
| external suites | 2 |
| development of something else | 2 |
| not stated | 5 |

| What would have stopped it (one each, INFERRED) | n | Share | Rows |
|---|---:|---:|---|
| a type: does not compile | 2 | 4 % | 57 240 |
| an interface: one accessor, table or constructor | 30 | 53 % | 1 5 6 37 38 56 64 72 73 109 119 123 124 125 127 129 145 148 166 195 202 217 222 229 230 231 244 250 257 260 |
| a checker rule on VIR or machine code | 11 | 19 % | 20 27 39 122 128 139 179 190 210 227 249 |
| equivalence, random programs, proof | 8 | 14 % | 26 107 108 168 173 174 193 255 |
| only a test of that behaviour | 6 | 11 % | 4 11 216 219 220 253 |

The interface group is generous: an accessor stops a bug only if nobody can go round it. Types are the means to *enforce* it (private `a`, `b`, `c`).

### Examples with the code

**Width.** #57 (fix caca937e9a), an invoke's 32-byte result: `x64_mov(ctx, d, from)` copies 16 bytes of any vector register. #240 (b27a019006), the same bug on arm64:
`(d ? 0x1e604000u : 0x1e204000u) | vd` takes a vector for an `f32`. #260 (0eae5654c4): `.flags = copy.width_log2[k] | align << 4`; the logarithm of 16 does not fit its two bits.

**Who reads it.** #38 (f0d84db6ee): `for (unsigned f = 1; f <= 2; f++)` over a record's fields, the index register is field 3. #56 (dd550572d0): a scalar sum also "reads" its result's
upper lanes, and that was taken for an operand. #39 (538fbd04ca): `return lane != 8;` did not ask whether the next instruction reads the value at all.

**Lists.** #1 (962b911fcf): `arguments = &f->extra[call.c]; integer_of(f->insns[arguments[0]])`; `extra[c]` is the *count*. #257 (794092caa6): a hand-made `vir::Insn ret{.op = Ret}` with no list when it is empty.
#230 (995cfbcf7e): `f->insns[in->a].type == I64` in six places for the width of a switch's cases.

**Stale.** #6 (cfbdc4ebf4): a record index taken before a pass that inserts records. #250 (615aa03ca8): `while (e->records[j].opcode == A64OpLabel)` reads places that the same in-place rewrite has overwritten.

### The types, where I can write them

These compile with clang 23, and each marked line is refused (MEASURED, `tmp/05-miscompiles/sketch.cpp`, `-DBAD1` to `-DBAD4`). No allocation, no library container.

```cpp
// 57, 240: the width is in the register's type. x86's allocator knows widths only at run time, so the other form is move(Value, to, from).
template <Class C, unsigned Bytes> struct Reg { uint8_t number; };
template <Class C, unsigned B> void move(Reg<C, B> to, Reg<C, B> from);      // move(Xmm, Ymm): error

// P1 of #2406: sp is 32 among the records, 31 in the word
class BaseField { uint32_t bits; explicit constexpr BaseField(uint32_t b) : bits(b) {}
  public: static constexpr BaseField of(RecordReg r) { return BaseField(r.number == 32 ? 31u : r.number & 31u); }
          constexpr uint32_t word() const { return bits << 5; } };          // BaseField f = r.number: error

// 1, 125: a list is read with its length
struct ValueList { const uint32_t *at; uint32_t size() const { return at[0]; }
                   Value operator[](uint32_t i) const { return {at[1 + i]}; } };
struct CallView { const Function &f; const Insn &in; ValueList arguments() const { return {&f.extra[in.c]}; } };

// 129: a decided frame gives out no slot
class FrameBuilder { uint32_t size = 0;
  public: Slot slot(uint32_t bytes); FrameLayout finish() &&; };            // FrameLayout::slot: does not exist
```

P1 counts as a type case, so with PR #2406 it is 3 of 59. 129 is left among the interfaces: the type state works only if every pass that wants a slot is given the builder, and the fault was the order of two passes.
What I could **not** write a type for: 27, 39, 122, 249 (a question about liveness), 109 (which bytes are read), 26, 108, 173 (logic), 193, 255, 227 (what memory means).
Analyses tied to a version of the function would be a run-time check; no strict entry was a cached analysis used after an edit. The nearest is 166, where the function itself was half edited.

### Where the checks end

`-fvir-verify`, `-fvir-check` and `vir-equiv` see VIR, and ten strict entries say that what those checks see was right: 38, 56, 57, 109, 122, 127, 128, 129, 249, 250 (RECORDED). P2 is one more.
`vir-equiv` itself is strong inside its reach: 5,408 sources and 28,700 functions at `-O2`, 0 differ (RECORDED, doc/PLAN-invariants.md), but it cannot run x86 operations or inline asm.
The review of 2026-12-25 says arm64's record folds are "checked by nothing" (RECORDED, doc/REVIEW-codegen-2026-12-25.md). Issue #2195, a check of machine code after the last clean-up, is open.

## C. Typing holes in today's code

MEASURED with `grep -rnE --include=*.cpp --include=*.h --include=*.cppm --include=*.inc PATTERN src/vir src/codegen src/arch` (189,754 lines), 2027-01-02. Lines, not occurrences; (c) a count by script without `.inc`.

| Hole | Lines | Pattern or note |
|---|---:|---|
| name `uint32_t` | 14,708 | `\buint32_t\b`; src/vir 9,699 (passes 6,986), src/arch 2,993, src/codegen 2,016 |
| two `uint32_t` parameters side by side | 596 (c) | `\(.*uint32_t [a-z_]+, uint32_t [a-z_]+` |
| casts to an integer type | 4,169 | `static_cast<…int…>`; 2,285 (c) of them to 32 bits or fewer |
| `insns[…].a`, `.b`, `.c` | 772 | an operand by letter; 3,086 with the usual names of an instruction |
| `registers[N]`, N a literal | 385 | x86-64's record fields |
| raw arm64 words | 227 | hex literals of instructions |
| switch over an operation with `default:` | 134 of 135 (c) | 115 of 115 over VIR's, 19 of 20 over records' |
| `vir::Insn{` or `{.op =` in passes | 378 (c) | `emit<` in passes: 0 |
| flag bits by literal number | 87 (c) | the same bit means different things per operation, `include/vir/vir.h` ~375-440 |
| `strcmp`, `strncmp` | 357 (c) | 214 in x86-64's assembler, 60 + 26 in its code generator |
| x86 operations known by name | 36 | `x64_x86_operator_is(in.c, "pand")` |
| `Op::X86` in shared code | 32 (c) | src/vir, src/codegen |
| tests of the target in shared code | 199 | a loose pattern, an upper bound; 12 (c) in src/vir by a strict one |

What is already typed (the code, not the plans):
- `include/vir/build.h`: `vir::emit<Op::X>` checks number and kinds of operands at compile time. Only **making** is typed, and only in the builder; passes do not use it. Reading is raw everywhere.
- The steps TB2 (half) and TB4 (passes) are open (doc/PLAN-vir-typed-build.md, issue #2197). That plan **tried** typed addresses on 2026-12-11: over 200 errors, nearly all where only the C++ type knows, so each would be a run-time check that `emit` already makes. Its rule: a step that only renames `uint32_t` does not land.
- `insn_add` checks each new instruction against the table in every build: +0.9 % instructions at `-O0`, +0.6 % at `-O2` (RECORDED, same file).
- x86-64's records have a table of what each field reads and writes, without class or width; arm64 has a record of its own shape.

A `default:` in an operation switch is not in itself a fault: with about 130 operations a rule for three needs it. No strict entry says that a new operation fell into a `default:`. 195 is the reverse: a case was added to a group where it did not belong.

## D. Others' experience

| System | What is typed or checked | What it gave, what it cost |
|---|---|---|
| Cranelift, entity ids | each index is a new-type and maps take only their key | the crate's reasons are type safety and 32-bit indexes ([source](https://github.com/bytecodealliance/wasmtime/blob/main/cranelift/entity/src/lib.rs)); no bug count found |
| Cranelift, ISLE | selection rules in a typed language, `Value` apart from `Reg`; overlapping rules are refused | 27,000 lines moved in a year with "a relatively low defect rate"; the overlap check found rules that could never fire ([2023](https://cfallin.org/blog/2023/01/20/cranelift-isle/)). No compile-time figures there |
| the same, its limits | | CVE-2023-26489 (9.9/10): an x86-64 rule moved a 32-bit shift into a 64-bit address, and it type checks. CVE-2026-34971 is again an address rule (arm64, a shift masked wrongly) |
| Crocus (ASPLOS 2024) | an SMT proof per rule | 3 known bugs reproduced, 2 new ones; 98 rules, 377 type cases: 245 proved, 28 timed out, 4 failures that were no bugs; 349 cases in 5 minutes. About 1,000 lines of annotations. No i128, floats, vectors or side effects ([paper](https://cs.wellesley.edu/~avh/veri-isle-preprint.pdf)) |
| Cranelift, allocation checker | follows which value each register holds | about 700 lines against 25,000 of allocator; linear; used in fuzzing and not by default ([2021](https://cfallin.org/blog/2021/03/15/cranelift-isel-3/)). Ours shared the allocator's view once (#179) |
| Alive2 (PLDI 2021) | each pass's output refines its input, bounded | 47 new bugs in LLVM from its own unit tests, 28 fixed by then; the whole suite takes about 2.5 hours on 8 cores ([paper](https://www-old.cs.utah.edu/~regehr/alive2-pldi21.pdf)) |
| LLVM | typed classes of instructions (`LoadInst`); `Register` and `MCRegister` both convert from `unsigned` without a word | `getOperand(N)`/`setOperand(N)` with a literal: 14,324 uses in Transforms, CodeGen and Target/X86 (MEASURED, work/llvm-project 4dc42a5c4a). In InstCombine 1,394 `getOperand(N)` beside 6,506 `m_…(` patterns. Typed views exist and are gone round |
| MLIR ODS | accessors, builders and verifiers generated from one table | its own document warns of C++ compile time of large dialects and offers to split the output (`mlir/docs/DefiningDialects/Operations.md`, "Sharded Operation Definitions"). No figures found |
| V8 Turboshaft | `OpIndex`, `V<T>` typed by representation; in debug builds the index knows its graph | compile time halved against Sea of Nodes, which had about 3 times the L1 misses ([2025](https://v8.dev/blog/leaving-the-sea-of-nodes)). V8 credits the graph's form, not the types |
| rustc | `newtype_index!`, a table per index type | range `0xFFFF_FF00` leaves a niche for "none" ([macro](https://github.com/rust-lang/rust/blob/master/compiler/rustc_index_macros/src/newtype.rs)); no published cost found |

Alive2's classes resemble ours in one respect: of the failures it explains, 17 are about memory, 9 about vectors and 4 about plain arithmetic.

**Cost of typed views, for us** (MEASURED; 2,000 small functions that match a store of a load, raw fields against `Index<Tag>` plus `as<Store>()`; `perf stat -e instructions:u`, G; `tmp/05-miscompiles/typecost/gen.py`).
v++ is the optimizer-2g branch's, ahead of main.

| Compiler | Raw | Typed | |
|---|---:|---:|---:|
| clang 23 `-O0` | 4.74 | 5.76 | +21 % |
| clang 23 `-O2` | 14.72 | 17.76 | +21 % |
| v++ `-O0` | 1.87 | 3.23 | +73 % |
| v++ `-O2` | 2.62 | 4.81 | +83 % |

At `-O2` clang's code is identical for both (22 lines of assembly). v++'s is not: 21 instructions raw, 27 typed, with a test of an address that cannot be null. The file is nothing but views, so this is the worst case and not an estimate for vroom.
One oddity: with `-fsyntax-only` clang is cheaper on the typed file (1.92 against 2.90); I did not find out why.

## Claims of the proposed plan

`prior/PLAN-codegen-rewrite-proposed.md`, my area only.

**(a) How many entries its design would have stopped.** INFERRED, strict rows, one best part each.

| Part | Clearly | Partly, or only if applied with care |
|---|---|---|
| typed indexes | none | none |
| views of operations, made from the table | 4: 1 125 230 257 | 2: 229 260 |
| values that keep their number | none | none |
| one analysis of memory | none | 2: 166 174 |
| machine records with class, width, read or written | 4: 38 56 57 240 | 7: 27 122 249 72 73 145 202 |
| **sum of 57** | **8 (14 %)** | **11 (19 %)** |

- The ceiling is 19 of 57 (33 %); 38 (67 %) are untouched. Of the 51 without assembler text: 8 clearly, 7 partly.
- 38, 56 need the *roles* of an operand right, including "kept of the result"; "read or written" alone would have let 56 through. 72, 73, 145, 202 count only if the assembler for users' text matches the same table.
- Kept numbers are no answer to the stale positions on record: 6 and 250 are indexes of machine records, and 129 is an order of passes.
- One memory analysis does not answer 193, 227 and 255: there the *rule* was missing, and one wrong analysis would be wrong everywhere.
- All of it leaves the 89 of lowering as they are. The plan's facts from the front end touch that border, and can add to it, see (c).

| Claim | Verdict | Evidence |
|---|---|---|
| "Most open rows of 'What the entries ask for' ask for this" (machine records) | **WRONG** | below |
| "about 12,000 lines name `uint32_t`" | PARTLY | 14,708 on main and 14,734 on optimizer-2g (a95c5b2e05) by one method. With `include/vir` and the like 15,560 and 15,598. I could not get the coordinator's 16,227. The order of size is right; the number is too low |
| `a`, `b`, `c` are "a value, an immediate, a table index or an extra offset" | CONFIRMED | `include/vir/vir.h`; 772 raw reads in C |
| "Two back ends at once. A miscompile has to be fixed in both" | CONFIRMED as a risk | the log's own record of two classifiers: 76, 79, 80, 221 |
| "the old and new halves can be translated to each other" | NOT CHECKED | |
| "7 files … ask whether a load sees a store" | NOT CHECKED | another area; issue #2194 asks for one analysis |

**(b) The rows one by one** (document lines 44-72, 29 rows). Done: 50; done but for the old analysis: 49. Left: 27.

| Would the machine table answer it? | Lines | n |
|---|---|---:|
| yes | 61 move with its value, 62 class and width, 64 operand or kept, 65 ask the record again, 70 the encoding | 5 |
| partly | 53 who reads last, 57 a record that can leave the block, 66 does it read the value | 3 |
| no: frame, layout, unwinding | 51 52 54 55 | 4 |
| no: lists and layout in VIR (views) | 47 56 69 | 3 |
| no: liveness, bytes read, a second checker | 58 67 68 | 3 |
| no: tests and interpreter | 46 48 59 | 3 |
| no: sema and lowering | 44 45 60 63 71 72 | 6 |

5 of 27 is 19 %, with the partly ones 30 %. It is the largest single group, but not "most".

**(c) New ways to be wrong that the parts add** (INFERRED, with what the record has of the kind)

| Part | Risk | Seen already |
|---|---|---|
| use lists, lists of work | an edit that does not update them: a reader left with the old value, or a value deleted that is read | 250 and 166 read a structure that was half edited |
| cached dominators, loops, escapes, frequencies | "an edit says what it invalidates": forgetting to say it is silent | 2146d27afa (only slow); 129, a decision older than what it depends on |
| values with kept numbers | number order no longer means program order, and a pass that compares numbers is wrong without a message | none on record; I did not count the places that compare positions today |
| order of a list of work | results depend on the order; a fault needs an exact sequence of edits | 193: a fold behind the vectorizer made the pass's output wrong |
| attributes from the front end | wrong, or right for the source and not for VIR | 227 and 25: `pure` of a function whose result is in memory. 126: no-wrap under `-fwrapv`. 231: `inline` taken for "not replaced" |
| the same, after inlining | "does not throw", "not null", a loop's blocks, an access's member may hold for the call and not for the copy | 11: a frame's address is the caller's after inlining. No entry on record for the others |
| a local that is a value from the start | a local written between `setjmp` and `longjmp`, seen by a handler or by asm | 258 (lowering) |
| two translations between old and new | a third place for each fact | the "two classifiers" rows |

## What this implies

1. The record does not by itself justify a new representation: 67 % of the strict entries would have happened with the proposed design (a).
2. What it does support most is in the machine layer: 34 of 57 are in selection, allocation, records or encoding, and 10 say that the VIR or the allocation the checks saw was right (B, "Where the checks end").
3. A check of machine code behind the last clean-up (issue #2195) answers 27, 39, 122, 190, 249 and is worth having with or without a rewrite. Cranelift's is about 700 lines.
4. Operand roles must have at least four values (read, written, both, kept of the result), and the width; 56 and 57 are the test.
5. Typed indexes should be argued for by readability and cost, not by this log: 0 of 57.
6. Views pay where the raw fields are private. LLVM's 14,324 literal operand numbers show what happens otherwise; our passes have 378 hand-made instructions and no `emit`.
7. One memory analysis needs its rules first (193, 227, 255) and a random test with tags and integer addresses, or it makes one fault general.
8. If analyses are cached, a debug build must recompute and compare them; nothing in types catches a stale one.
9. Measure the views with v++ before they are everywhere: 27 instructions for 21, and +83 % compile work in the worst case.
10. Random programs and the interpreter found bugs that reading did not; extending them to the target's operations (row 48) covers 168 and P2, which no type does.

## Gaps and doubts

- Origin, cause and prevention are one reader's judgement. The prevention column is the softest: "an interface" stops a bug only if it would have been used there.
- "Found by" is as the entry says. 5 strict entries do not say; among the other 206 it was taken by patterns, and 61 do not say.
- Share by origin is the share of what was *found and logged* in ten days, in which the front end had the most work. It is not a rate per line or per commit.
- Reviews found 20 of 57, and the authors log what reviews find; codes that nobody reviews (arm64's records) look better than they are.
- Not read: each of the 1,973 commits; commits whose message does not say "wrong". Not run: any build or test of vroom.
- No published figure found for the compile-time cost of MLIR's classes, rustc's indexes, ISLE or Turboshaft's types alone. The OOPSLA 2025 work that covers nearly all of arm64's rules was seen only as an abstract; the paper did not download. CVE-2026-34971 was read in a search result, not in the advisory.
- The view benchmark is one synthetic shape, on a branch's v++.
