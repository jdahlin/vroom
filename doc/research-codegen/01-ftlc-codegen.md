# 01: FTLC's back end: why it is fast, and the price

## Summary
1. Behind the front end FTLC needs 2.19 G instructions for Stockfish `-O2` (AVX2), v++ 6.20 G: 2.8x. **1.16x is work repeated over 23 units, 2.4x is cost for the same work.** At `-O0`: 7.9x = 1.6x repeated x 4.9x.
2. SQLite (C, 2 units, almost nothing shared) confirms it: 5.2x at `-O0`, 3.5x at `-O2`, with front ends of equal cost.
3. Joining units helps v++'s *front end* far more: 15.88 to 1.86 G, against 0.87 G saved behind it at `-O2`.
4. `-O0` is fast because there is almost no back end: one walk per function, one linear register scan, bytes written directly, no machine IR, no assembly text, no object file.
5. `-O2` is fast because of cheap passes, not few: about 100 calls in a fixed order, skipped by cheap tests, with clean-up only after a change. No worklist, no maintained use lists, no global fixpoint.
6. Passes before and after inlining are about 1.65 G of the 2.19 G; code generation is 0.41 G.
7. `-O1`, `-O2` and `-O3` are one level: the programs are byte-identical.
8. Several sources are always one program. `-c` writes the *source text* into an ELF wrapper; the link does all the work, and does it again after every change unless the cache is on.
9. With the cache, one changed constant costs 1.49 G instead of 2.88 G; an unchanged program still costs 1.38 G.
10. The price: no real objects, no libraries, no unwind tables without `-g`, a hand-ordered optimizer of 57 k lines and a 9.8 k line x64 file. Its code is not slow: in a Stockfish build without AVX it used 0.6x v++'s cycles.

## How this was measured
- Source read: FTLC 0.6.2 (af021ce), `build/research/ftlc-src/src`; paths below are relative to it. **Binary measured: 0.5.10** (`bin/ftlc-symbols`), so counts and source are not the same version.
- v++: `claude/optimizer-2g-efa990`, 2027-01-02, ahead of main in compile speed and without #2365.
- `perf stat -e instructions:u`, one core, `-j 1 --cache=off`. The machine was shared (load 8 to 14), so time and cycles are weak evidence and instructions are good.
- Inputs: Stockfish 17.1, 23 files, `-std=c++17 -DNDEBUG -DUSE_AVX2 -DUSE_PEXT -mavx2 -mbmi2 ...`, network not embedded; SQLite 3.50.4 `sqlite3.c` + `shell.c`. Variables and scripts: `build/research/tmp/01-ftlc-codegen/` (`env.sh`, `cls.py`, `ph.py`).
- "Joined" is one file that includes the 23 sources (`joined.cpp`), with two clashing names renamed.
- v++ could not link the AVX2 Stockfish with `-stdlib=vroom` (undefined `basic_stringbuf::str() const`), joined or not. Totals marked `*` stop there; the joined `-c` totals are complete compiles.

MEASURED unless marked RECORDED (from a document) or INFERRED.

## 1. The gap, in two factors

| Stockfish, AVX2, G instructions | `-fsyntax-only` | `-O0` | `-O1` | `-O2` | `-O3` |
|---|---:|---:|---:|---:|---:|
| v++, 23 units * | 15.88 | 18.39 | 21.88 | 22.08 | 22.34 |
| v++, joined * | 1.86 | 3.46 | 7.00 | 7.23 | 7.50 |
| v++, joined, `-c` | | 3.41 | | 7.19 | |
| FTLC, 23 files on the command line | 2.71 (not joined) | 1.01 | 2.88 | 2.88 | 2.88 |
| FTLC, joined file | 0.51 | 0.83 | 2.70 | 2.70 | 2.70 |

| Behind the front end, G | v++ 23 units | v++ joined | FTLC joined | repeated | same work | total |
|---|---:|---:|---:|---:|---:|---:|
| Stockfish `-O0` | 2.51 | 1.55 | 0.32 | 1.62x | 4.9x | 7.9x |
| Stockfish `-O2` | 6.20 | 5.33 | 2.19 | 1.16x | 2.4x | 2.8x |
| SQLite `-O0` (2 units) | 3.62 | | 0.69 | about 1 | 5.2x | 5.2x |
| SQLite `-O2` (2 units) | 18.01 | | 5.18 | about 1 | 3.5x | 3.5x |

**The plan's 6.02 against 2.03 G** (INFERRED, by scaling with the factors above): of the 3.99 G difference about 0.84 G is work repeated over units, about 0.16 G is accounting (FTLC's 2.03 leaves out lowering, memory functions and writing; on equal terms it is 2.19), and about 3.0 G is cost for the same work.

Per IR instruction that reaches code generation. v++'s numbers are RECORDED in the plan (G and lowered VIR instructions). The two IRs are not the same, so read these as orders of magnitude:

| | IR instructions | G behind the front end | per IR instruction |
|---|---:|---:|---:|
| FTLC Stockfish `-O0` | 207,000 | 0.32 | 1,500 |
| v++ Stockfish `-O0` (plan) | 152,000 | 2.30 | 15,100 |
| FTLC Stockfish `-O2` | 153,000 | 2.19 | 14,300 |
| v++ Stockfish `-O2` (plan) | 120,000 | 6.02 | 50,200 |
| FTLC SQLite `-O0` / `-O2` | 529,000 / 429,000 | 0.69 / 5.18 | 1,300 / 12,100 |

Counts are `ir_after` of `--facts=FILE`, runtime functions included. Functions in the output: Stockfish 2,147 at `-O0` (1,096 of them runtime) and 586 at `-O2` (344 runtime); SQLite 5,428 and 4,277.

## 2. Where FTLC's instructions go
Samples in program order, cut into phases by a script, so the borders are approximate (`ph.py`, `-c 400009`/`500009`/`200003`):

| M instructions | sf `-O0` | sf `-O2` | sq `-O0` | sq `-O2` |
|---|---:|---:|---:|---:|
| Front end, with splicing the units | 684 | 686 | 693 | 693 |
| Lowering to IR | 72 | 64 | 170 | 150 |
| Clean-up before inlining, inlining, whole-program facts | 46 | 574 | 28 | 1,115 |
| Passes after inlining | 41 | 1,081 | 59 | 2,379 |
| Code generation | 148 | 407 | 336 | 1,277 |
| ... linear scan | 22 | 121 | 35 | 431 |
| ... liveness and intervals | 28 | 99 | 71 | 310 |
| Memory functions inside the last two phases | 12 | 62 | 29 | 182 |
| Writing the executable | 5 | 4 | 12 | 14 |

- By source file, sq `-O2`: `simplify.cpp` 12.3 %, `codegen.cpp` 8.2 %, `cfg.cpp` 7.4 %, `regalloc.cpp` 7.4 %, `lvn.cpp` 7.1 %, `funcalloc.h` 5.3 %. The profile is flat: the largest single function is 3.3 %.
- Counting uses and building use lists from nothing each time is about 3.1 % of sq `-O2` (`count_operand_uses` 1.86, `UseLists::build` 1.23).
- Calls in one sf `-O2` run (gdb breakpoint counts): `optimize_function` 447, `cleanup_function` 4,360, `simplify` 10,017, `simplify_cfg` 13,975, `dead_code` 7,420, LVN 768, `linear_scan` 611, `compute_dominators` 1,374, `AliasInfo` 1,592. So a function is scanned by `simplify` many times; the scans are cheap.

## 3. IR
- `Inst` is exactly 64 bytes, one cache line (`ir/ir.h:192`, assert `:269`): opcode, type, memory type, flags, id, block, immediate or callee, and two operands inline (`OpList`, `:99`); more go to the heap.
- Operands are direct pointers. **There is no use list**; passes count or build uses on demand (`ir/cfg.cpp:70`, `:179`).
- `Block` is two cache lines (`:277`, `:415`). Its instructions are a contiguous vector of pointers, not a linked list: walking is fast, inserting shifts.
- 11 types (`:17`); pointers are I64. About 100 opcodes, so a class of them is a two-word mask.
- SSA with phis. Locals start as `Alloca` and are promoted only above `-O0`. Constants are instructions in blocks.
- Memory: a thread-local bump arena (`support/common.h:101`). A finished function's instructions and blocks go to a free list (`ir/cfg.cpp:400`, `:418`) and are used again by the next, so the working memory stays in cache.
- Side tables are dense arrays indexed by the instruction's id. Ids are renumbered only when few are live (`compact_ids`, `ir/cfg.cpp:681`).

## 4. Passes
**Levels** (`driver/main.cpp:1059-1062`): `-O0` is 0, `-Os`/`-Oz` 2, every other `-O` is 3; with no `-O` it is 3 (`:1636`). Checked: Stockfish at `-O1`, `-O2` and `-O3` and SQLite at `-O1` and `-O2` give identical files.

**`-O0`** (`ir/pipeline.cpp:1127-1252`): one walk per function that folds constant conditions, simple built-ins and extensions, and notes which values cross blocks. Tiny library functions are inlined. Then each function goes directly to code generation.

**Above `-O0`** (`:1260-1345`):
1. `cleanup_function` on every function: lower built-ins, clean the CFG, promote locals, up to 8 rounds of simplify + dead code, tail recursion.
2. Whole-program facts: write summaries, `noreturn`.
3. Inlining bottom-up over call-graph components; a caller is cleaned again only if something was inlined (`ir/inline.cpp:2738-2743`).
4. Constant arguments, results and arguments in registers, no-capture; equal functions found, compiled once and copied (`:1005`).
5. `optimize_function` (`:329`) for each function, and code generation at once after it. In order, by group: memory copies, switches, constant branches, scalar replacement; if-conversion, LVN, LICM; loop promotion, unswitching, branch simplification; unroll-and-jam, memset idiom, loop vectorizer, unroller; dead stores, reassociation, SLP; select and branch shaping, prefetching, constants, sinking, switch lowering.

**How repeated work is avoided**
- `GATED(condition, pass)` (`:198-201`): skipped unless a cheap fact holds (has a loop, has floats, has a switch). Checked builds run the skipped pass anyway and fail if it would have changed something.
- Clean-up runs only if the pass reported a change.
- Reverse post-order, dominators, loop depth and reachability are kept with the CFG's epoch (`ir/cfg.cpp:232-250`); CFG edits raise the epoch by themselves. Alias information, use counts and memory facts are **not** kept.
- `simplify` passes over instructions that have no rule in a tight loop (`next_rule_candidate`, `ir/simplify.cpp:1248`) and applies replacements in a batch.

**What it does not do:** no fixpoint over the pipeline, no worklist simplifier, no general memory SSA, no MIR passes, no instruction scheduling seen, no profile unless asked.

## 5. Selection, registers, encoding
- **No machine IR.** `analyze()` (`arch/x64/codegen.cpp:919`) marks IR instructions that their user will absorb (`Fold`, `:310`): addresses, load operands, compare-and-branch, read-modify-write, `lea`. Emission is one large switch (`inst_body`, `:7377`).
- **Registers:** linear scan over live intervals with splitting, never graph colouring (`backend/regalloc.cpp`, split limit `:421`). Liveness is solved only for values that cross blocks (`backend/liveness.h:25`, `:47`). `-O0` has its own one-pass scan (`backend/funcalloc.h:867`). If there are spills, intervals are split at loops and cold code and the scan runs again (`:869`, `:884`): 611 scans in the whole sf `-O2` run.
- Spilled values are used as memory operands or through a scratch register at emission; there is no "rewrite and allocate again" loop.
- Fixed registers and calls are positions with a mask; two-address form is a hint to the allocator (`:2051`) and is settled at emission.
- **Encoding:** small inline functions write bytes, with the opcode as a literal at the call (`arch/x64/x64_asm.h`, 605 lines). No instruction table, nothing generated, no check that an opcode and its operands fit.
- **Branches:** 32-bit first; above `-O0` shrunk to 8 bits until stable, then the code is moved together (`relax_branches`, `:3784`).
- **Linking** is the end of code generation: each function's bytes are appended in module order, equal code is folded (`append`, `:171`; `fold_into`, `:123`), addresses are patched in memory, and an ELF without section headers is written (`os/linux/elf.cpp`). It costs 4 to 14 M instructions.
- `-S` disassembles the finished program with `objdump` (`driver/main.cpp`, after `exe.write(tmpl)`).
- a64 has the same allocator and its own selection (5,685 lines). wasm (2,394 lines) I did not read in detail.

## 6. Several sources in one module
| Question | FTLC |
|---|---|
| Joining | `pull_units` (`driver/main.cpp:2910`) splices all sources into one text with a mark between units; one parser and one `Program` see it |
| Names | Most work is done in the front end, **before** the back end: `tu_defs_` records which unit defined a function (`front/parse_decls.cpp:7614-7660`); unnamed namespaces get a name per unit, `(tuN-anonymousK)` (`front/parser.cpp:2030`) |
| Internal linkage | Two files with their own `static s()`, `static g` and unnamed-namespace `S` gave the right result (test in `tmp/01-ftlc-codegen/mu`) |
| Inline functions | The first body is kept and the later ones are skipped; a different body gives the warning `-Wodr`, and the first is used |
| Static data of inline functions | One object, as the standard asks (same test) |
| What is lowered | Only what is reachable from `main` (`ir/lower.cpp`, `reach`) |
| Optimization gained | Calls across files are ordinary calls: in the test `main` was reduced to one load, one store and additions. Every function is visible, so summaries, constant arguments and register results apply to all. I did not measure what this gains in run time |
| Settings that differ | One optimization level for the program, the highest (`:3557`); units that differ in `char` signedness or `-fgnu89-inline` are an error |
| `-c` | An ELF file with one section `.ftlc.tu`: source text, paths and options (`serialize_unit`). 23 objects, 1.4 MB. No code |
| Several outputs | `-c` of 23 files cost 2.74 G, then **each** link the full 2.87 G (`-O2`) or 1.00 G (`-O0`). Two programs that share sources compile them twice |

**Threads.** The unit of work is one function, largest first, taken with an atomic counter (`support/support.cpp`); output goes to private buffers and is appended in module order. `-j 1` and `-j 6` gave identical files. Wall time sf `-O2` 0.42 to 0.23 s and `-O0` 0.14 to 0.11 s with 6 threads (single runs on a loaded machine).

**Memory** (peak resident): sf `-O0`/`-O2` 108/137 MB, 204 MB at `-O2 -j 6`; v++ on the joined file 84 MB. SQLite `-O2`: FTLC 223 MB, v++ 187 MB.

**One changed file** (sf `-O2`, `--cache`, off by default):

| Build | G |
|---|---:|
| No cache | 2.88 |
| Cache empty | 3.01 |
| Nothing changed | 1.38 |
| A comment, or an unused function | 1.38 |
| One constant in `search.cpp` | 1.49 |
| One constant in `types.h` | 1.59 |

The result after the changes was byte-identical to a build without cache. Function code is reused, but the whole front end runs every time. I do not know why the unchanged build was not answered by the whole-command lookup (`driver/main.cpp:4524`), nor what the 0.6 G beyond the front end and lowering is.

## 7. Fast by design, fast by doing less

| By design | Evidence |
|---|---|
| One-line instruction, arena, memory reused per function | section 3 |
| Skipped passes, clean-up only on change, CFG facts kept by epoch | section 4 |
| No second representation: IR to bytes | code generation 0.15 G (`-O0`), 0.41 G (`-O2`) |
| Liveness only for values that cross blocks; one scan for most functions | section 5 |
| Each inline function once | 1.16x at `-O2`, 1.6x at `-O0` for v++ |

| By doing less | Evidence |
|---|---|
| No objects, archives, symbols or general linking | 4 to 14 M to write the program |
| No unwind tables without `-g`; exceptions are a flag tested after calls | `docs/differences.md`, `ir/lower.cpp:2016-2117` |
| Unreachable functions never lowered | section 6 |
| Its own library, and a store of finished library code | RECORDED: saves 0.10 of 2.98 G at `-O2`, nothing at `-O0` |
| Much is refused: prebuilt libraries, shared libraries, OpenMP, most sanitizers | `docs/differences.md` |

I did not measure how much each row is worth, except where a number stands.

## 8. The price
**Speed of the code** (one run of SQLite and of `-O0`, three of Stockfish `-O2`; outputs and node counts agreed):

| | instructions, G | cycles, G |
|---|---:|---:|
| SQLite script `-O2`: clang / v++ / FTLC | 2.88 / 2.99 / 2.77 | 1.03 / 1.05 / 0.97 |
| SQLite script `-O0`: v++ / FTLC | 5.23 / 5.25 | 2.02 / 2.11 |
| Stockfish `bench 16 1 6`, **no AVX**, `-O2`: v++ / FTLC | 3.21 / 3.81 | 1.58-1.59 / 0.90-0.93 |
| the same, `-O0`: v++ / FTLC | 13.48 / 8.74 | 5.23 / 3.32 |

- So "its code is worse" is **not** what I found. In the build without AVX v++ runs fewer instructions in 1.7x the cycles (three runs). I did not look for the cause; it is worth an issue.
- RECORDED, AVX2 `bench`, `-O2`: v++ 2.81 G, FTLC 3.49 G instructions. I could not repeat it with cycles, because v++'s AVX2 build did not link.

**Size in lines** (`wc`; FTLC 0.6.2, vroom main 92bcfbc932):

| | FTLC | vroom |
|---|---:|---:|
| IR and passes | 56,744 (`src/ir`, with lowering and inliner) | 83,035 (`src/vir`; 56,625 in `pass/`) |
| Shared code generation | 3,896 (`src/backend`) | 29,374 (`src/codegen`) |
| x64 | 13,165 | 40,377 |
| arm64 | 7,059 | 24,627 |
| wasm | 2,394 | 11,788 |
| Assembler, objects, linker | 2,214 (`src/os`, writers only) | 28,425 (`as`, `ld`, `obj`) |

vroom's columns hold things FTLC has not: a linker, an assembler, debug and unwind tables.

**Code smells:** selection is thousands of nested, order-dependent conditions; almost no comments; fields doubled under `#if FTLC_CUDA`; opcodes as bare numbers; 86 lines in `ir/` and x64's `codegen.cpp` match a comparison with a name string (`== "__ftl_` or `name == "`). It is not a model for a typed code generator or for "no strcmp".

## Claims of the proposed plan
| Claim | Verdict | Evidence |
|---|---|---|
| FTLC's back end is 1.63 G + 0.40 G | PARTLY | Code generation 0.41 G and passes with inlining 1.65 G measured again. It leaves out lowering, memory functions and writing; all of it is 2.19 G joined |
| 6.02 and 2.03 G count the same thing | WRONG | 23 units against one, and v++'s 6.02 includes lowering (0.66) and writing (0.27). Equal terms: 5.33 against 2.19 G, 2.4x |
| `-O0` costs more than all of FTLC with its optimizer | PARTLY | 2.51 against 2.19 G as built; joined it is 1.55, which is less |
| "Parity with FTLC is meant for `-O0` and `-O1`" (line 125) | PARTLY | Meaningful at `-O0`: 1.55 to 0.32 G. FTLC has no `-O1`: what one would match is its full optimizer |
| FTLC "says what is possible" | PARTLY | 2.4x and 4.9x for the same work are real, but objects, symbols and unwind tables are work FTLC does not do |
| The number of visits is what costs | PARTLY | FTLC also scans again and again (10,017 `simplify` calls for 586 functions). It makes a scan cheap and skips passes |
| A worklist simplifier | Not supported by FTLC | Whole-function scans in limited rounds |
| Use lists that are kept | Not supported by FTLC | Built on demand, about 3 % |
| Stable value numbers | CONFIRMED | Pointers and stable ids, dense side tables |
| Ordered block list | PARTLY | Ordered, but a contiguous vector of pointers |
| Analyses kept until something changes | PARTLY | CFG facts only |
| Typed or table-driven machine instructions | Not supported by FTLC | No machine IR and no table |

"Not supported" means that FTLC gives no evidence for the design, not that the design is wrong.

## What this implies
1. Report the goal as two numbers: 1.16x from joining and 2.4x from cost for the same work at `-O2` (section 1).
2. Joining units is above all a front-end gain: 14.0 G against 0.87 G (`-O2`) and 0.96 G (`-O0`) behind it.
3. `-O0` has the largest gap for the same work, 4.9x on both kinds of input; FTLC's answer is a path with almost no passes and a single scan.
4. Skipping passes with cheap facts, and a checked build that proves the skip was right, is the most portable idea.
5. Passes are about 75 % of FTLC's time behind the front end, so the machine layer alone cannot close the gap.
6. Kept use lists need a reason other than speed seen here: building them costs FTLC 3 %.
7. Working over many units without real objects makes each link repeat everything. vbuild needs reusable results per function, and FTLC's cache shows both the gain (2.88 to 1.49 G) and the floor (1.38 G).
8. Names, internal linkage and duplicate inline functions are settled in FTLC's front end, so this goal reaches into sema.
9. Against a rewrite: FTLC's speed comes with an ordered list of special passes, the thing vroom's own plan wants to leave. Its structure is not the source of the speed in any way I could show.
10. `-O1` needs its own target; FTLC has none to compare with.

## Gaps and doubts
- The measured binary is 0.5.10, the source 0.6.2.
- v++'s AVX2 links failed, so its 23-unit totals lack most of linking, and its AVX2 program was not run. On SQLite the link is included.
- "Joined" is a file of includes. FTLC's own way with 23 files costs 0.18 G more, which I count as front end.
- FTLC's totals include its library; v++'s joined numbers use `-stdlib=vroom`, whose headers differ from FTLC's. Part of the 2.4x may be library code. SQLite does not have this doubt, and its gap is larger.
- Phase borders come from sample order, and lambdas were assigned to files by their callers.
- No measurement of what optimization across files gives in run time.
- a64 and wasm selection were only looked at, not measured.
