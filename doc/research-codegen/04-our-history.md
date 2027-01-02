# 04. Our own history: what worked and what hurt in code generation

Written 2027-01-02 against main `92bcfbc932` (16,856 commits, 14,063 without merges, first 2026-11-07).
"Branch" is `claude/optimizer-2g-efa990`, not in main.  Marks: MEASURED (run by me today), RECORDED (a commit, plan or PR says so; not checked), INFERRED.
"G" is 10^9 user instructions.

## Summary

1. Eight weeks had **four lowerings into the back end and two IRs**: direct emitters (26 days), pre-IR (34), C++ through C's tree (until 9 to 13 Dec), C++ straight to VIR twice (the first lived 17 days), C's walker (gone today).  Each replacement shipped.
2. **Replacements were fast; their tails were long.**  Most took 1 to 5 days of work, but the old one stayed for about 3 weeks where the last step was not scheduled (direct emitters, C's walker), and hours to days where it was.
3. **Compile cost is the largest pain by numbers.**  SQLite `-O2`: 4.2 G before the passes moved to VIR (7 Dec), 7.7 after; on another source version 11.2 on 23 Dec and 24.3 on 29 Dec; 20.4 on main today, 15.7 on the branch (MEASURED).
4. The gate that measured compile cost (`vbench gate`) was deleted on 15 Dec (`25e65bdbcf`); the doubling came 9 to 14 days later and I found no compile-cost gate in CI since.
5. **Passes came in a burst**: 58 rows on 16 Dec, 105 on 24 Dec, 158 on 29 Dec, 170 now.  150 files have been in `vir/pass/`; 14 (12 of them passes) are dead, all born 24 Dec or later and gone within five days.
6. Generated code did get better broadly: same 41 programs, limits at `-O2` from 1.40 to 1.17 times clang's instructions (geometric mean) in five days.  The general mechanisms gave it, not the narrow passes.
7. The register allocator is the one old part never replaced: 107 commits on its file.  Its frame accesses stopped at 1.95 times clang's, with the recorded reason that the choice of register is not where they come from.
8. Tests made the replacements possible: interpreter, `vir-equiv`, shape tests, object identity.  But of 263 miscompile entries about 79 were found by review, about 5 by random programs.
9. Of the proposed plan's ideas, **locals as values from the builder was here and was removed**; slots plus `promote` then compiled faster.  Typed handles failed once in sema, succeeded later.  Stable ids and use lists were only ever rejected on paper.
10. Main takes **about 80 non-merge commits a day under `src/vir`, `src/codegen`, `src/arch`** (24 Dec to 1 Jan).  Two back ends side by side through the plan's N6 is the largest risk that our own history points to.

## 1. Timeline

| Architecture | From | To | What replaced it, and why | Left behind |
|---|---|---|---|---|
| Direct emitter, arm64 (`arch/a64`) | 2026-11-07 `49e29cd161` | 2026-12-03 `4d7ab6b60d` (-10,588 lines) | VIR.  Owner decided "VIR for everything" 13 Nov (DECISIONS.md), then parked the move the same evening (`51812dc109`, "parked (owner, 20:58)") | record optimizer `opt.cpp` still selects `madd`, `ubfx`, shifted operands after allocation (REVIEW-codegen-2026-12-25) |
| Direct emitter, x86-64, through the shared walker | 11-10/11 | 2026-12-03 `a3082d585d` (-6,933) | the same | text records and stencils: `x86-stencils.h`, 4,588 lines (PLAN-x86-vir.md, #2116) |
| VIR, first `-O2` only, built through a pre-IR | 11-11 `0fe6d12951` (research), 11-12 `fc29fda926` (builder) | VIR stays | SSA needed for allocation, numbering, forwarding.  Default at every level 11-22 `69f04d7eb1` | |
| Pre-IR under the walker, with optimizations on it | 11-12 | 12-16 `8c8aa05ceb` | passes moved to VIR 7 to 8 Dec (P2 to P8), then SSA construction and pre-IR deleted 16 Dec (PI1 to PI3) | 18 days in which passes were written on the pre-IR that had to be ported |
| C++ rewritten as C's tree (`lower/`, 14.7k lines) | 11-17 | made default-off 12-09 `09a9803f5c`, modes dropped 12-13 `cd792ca9c5` | two trees built and walked, facts of C++ lost (PLAN-cxx-vir.md section 1) | none in main |
| C++ straight to VIR, first version (`vir-build/`, `emit/`) | 12-08 `24f1c75f47` | 12-25 `f30109d017` | the analysis it read was replaced (sema2) | `codegen/gen/`, which lived on |
| C++ straight to VIR, second version (`sema/lower/`) | 12-20 | today | | |
| C's walker over the tree (`codegen/walk/`) | 11-10 | 2027-01-02 `b4baffa1e2` | the library `codegen/gen/`, one lowering for C, C++, Rust (#2365) | `data-objects.cpp` still reads C's tree (PLAN-c-lowering.md section 7) |

All dates MEASURED from `git log`; reasons RECORDED.  The unchanging parts are the register allocator (greedy, in block order, checker
written first: `ac7a1d49ac`, then `ade2ef1533`, 11-11), VIR's format, and the object writers.

- **Allocators**: one design since 11-11.  On 29 Dec it was split into a driver and eleven parts, 245 lines more, 0.3 % more compile (CA9 in PLAN-codegen-architecture.md).
- **Instruction scheduler**: none exists or was tried.  MEASURED: no pass, no mention in `src/vir`, `src/arch`, `src/codegen` or OPTIMIZATION.md; the "scheduler" in our documents is the thread pool.
- **Vectorizer**: written on the pre-IR in a day (12 Nov, TSVC 28 to 82 of 120 loops), ported to VIR 7 Dec (`2d1c88864c`), wide lanes 27 Dec.  60 commits on the file with renames followed.

Size of `src/{vir,codegen,arch,include/vir,include/codegen}` without tests, assemblers included (MEASURED, approximate):

| | 11-13 | 11-22 | 12-07 | 12-16 | 12-24 | 12-29 | 01-02 |
|---|---:|---:|---:|---:|---:|---:|---:|
| lines, thousands | 72 | 97 | 136 | 139 | 160 | 210 | 197 |
| rows in `pass-table.cpp` | 0 | 22 | 33 | 58 | 105 | 158 | 170 |

## 2. Replacements: how they went

No plan that I read gives days, so "planned" can only be compared in scope and lines.

| Replacement | Work | Old and new beside each other | Estimate against result | Fallout |
|---|---|---|---|---|
| Direct emitters to VIR | decided 11-13, parked, done 12-03 | **3 weeks**, with per-function fallback | the gate said 834 of 2,210 kernel functions fell back (VIR-MIGRATION.md) | exceptions written three times: two direct emitters and VIR (`9bd585f266`, `93c67bf9bc`, `e836e7bc2b`, 24 Nov), nine days before the first two were deleted.  Windows' convention too (`a96fd9cb5c`) |
| Passes, pre-IR to VIR (P0 to P9) | 12-07 to 12-08 | 1 to 2 days, pass by pass, output kept identical first | budget 2 %; **cost 4,228 to 7,715 M, +82 %**; 6,680 M (+58 %) after five fixes, then paused (PLAN-vir-passes.md P10) | the compile cost, never won back as a step |
| Pre-IR deleted (PI0 to PI3) | 12-16, one day | none: changed in place | PI3: 1,500 to 1,900 lines planned, **726 came** | +2.1 % compile at `-O2` after PI2; text identical after PI3 |
| C++ to VIR (CV, U) | 12-08 to 12-09 default | 4 days to 12-13 | | recursion blow-up fixed next day (`61a27e516d`); 412 commits on `emit/` and `vir-build/` in a directory that lived 17 days more |
| sema to sema2 | plan 12-20 01:07, default 12-25 01:43, old one deleted 12-25 12:12 | **5 days**, no fallback by rule | rule "zero code from the old analysis" softened the same day to "proven logic may be ported" (`c43dba90eb`) | C++ for macOS and Windows, shared prefix, dynamic exception specifications, `-Wpsabi`, and the `cxx-sema` suite lost at deletion (R24-133, R24-154 to 159); macOS back the same day, Windows from 12-25/26.  Name kept until 12-29 (`2b6a46cbc9`) |
| C's walker to the library (#2365) | see below | 12 hours, inside one PR | | see below |

### Case study: C's walker, #2365

- **Waiting**: owner's decision 2026-12-08, started 2027-01-01.  24 days as a "decision never carried out", with both paths fed.
- **Time**: plan committed 01-01 16:46, trial L1 in at 21:23, walker deleted 01-02 04:51, merged 01-02 10:28 (+01:00).  About **12 hours from plan to deletion, 18 to merge**; PR open 17 hours (16:29Z to 09:28Z).  44 commits, 446 files, +24,969 / -42,555 (gh).  Without tests: +21,362 / -41,556 (MEASURED, `git diff --shortstat f8f6b21c25 92bcfbc932 -- src ':!src/test'`).
- **Lines**: net -20,200 in `src/`; the plan would "count on 13,000 to 15,000".  The one estimate found that was too careful.
- **Gate first**: the trial had limits for landing and for stopping, written before the code.  Result, SQLite compile -13 % at `-O0`, -3.5 to -4.3 % above; text -4.0 to -0.6 %; zlib run +0.6 to +0.7 % (RECORDED).
- **Order that worked**: measure the two languages on the same source (zstd, zlib) before writing; move one feature to the library at a time with C++'s objects compared byte for byte; fall back per function until the last step; the last step deletes.
- **Fallout found before merge**: five bugs by the arm64 kernel at L3, one a miscompile (a prologue in the wrong place); three by the ports that **no suite had**; an arm64 register variable in any register; `calloc`'s size read from the wrong operands (`constant-questions.cpp`, class D, "each pass reads the list by hand").  At least three entries in CODEGEN-miscompiles.md name #2158.
- **Fallout in the passes**: five were tuned to the walker's shapes and had to change: block frequencies, `tail-recursion`, `unroll-branches`, `aggregate-copy`, the allocator.
- **Not known**: it merged today, so bugs found later are not in this record.
- **Why it could be fast** (INFERRED): the target existed and was in use by two front ends; the old one was a client to remove, not a centre to replace.  A new VIR has every pass, both lowerings, LTO and the allocator as clients.  Do not scale 12 hours to it.

## 3. Compile speed over time

SQLite, `-c`, x86-64.  Three series that cannot be joined (source version and machine build differ):

| When | `-O2`, G | Source | What moved it |
|---|---:|---|---|
| 11-12 | 4.84 to 3.76 | `ac6639cd30` | builder's compile time, same object.  VIR's emit was 6.6 times the direct emitter's (3,335 against 508 M, VIR-MIGRATION.md G6) |
| 11-27 | 4.16 to 3.54 | `1a78a6e451` | smaller inline limit outside loops |
| 12-08 | 4.23 to **7.72** to 6.68 | PLAN-vir-passes.md, 3.50.4 | passes on VIR; then `finish` and canon fixes |
| 12-15 to 12-23 | 11.7, 12.2, 11.2, 11.2, 11.2 | CA0 table, 3.55.0 | flat for a week |
| 12-24 | 24.06 to 19.35 (main 20.69) | `c765f7d2f8` | the Skia passes; one quadratic reader search was 19 % of the compile |
| 12-29 | **24.3** | CA0 table | 101 pass files, 167 rows |
| 12-30 | 22.8 to 21.0 | `07aa24629b` | C inlined on VIR, text -16 % |
| 01-02 | 21.2 to 20.4 | PLAN-c-lowering.md | C through the library |
| 01-02, branch | 20.65 to **15.72** | branch log | below |

MEASURED today, branch's `v++`, SQLite 3.50.4, `perf stat -e instructions:u`, one core:

| | `-fsyntax-only` | `-O0` | `-O1` | `-O2` | `-O3` |
|---|---:|---:|---:|---:|---:|
| v++ (branch), G | 0.53 | 3.45 | 15.52 | 15.72 | 17.49 |
| clang 23, G | | 6.72 | | 74.58 | |
| text, KB, v++ / clang | | 1,082 / 1,027 | 1,178 | 1,208 / 1,101 | 1,333 |

So v++ still compiles this file with 4.7 times fewer instructions than clang at `-O2` and 1.9 times fewer at `-O0`, while 97 % of its
own `-O2` is behind the front end.  That is evidence against urgency as much as for a rewrite.

What moved cost, by kind:

- **Up**: canon after every changed pass (a quarter of SQLite's `-O2` on 29 Dec: 22,480 runs over 20.6 M VIR instructions at 257 machine instructions each); passes that renumber or rescan (`thread-branches`, `delete-loops`: 2,000 empty loops took 3.4 s); always-on checks, +3.4 % at `-O2` for the allocation checker (`8e38b5ef2a`) and +0.6 % for operand types (TB5).
- **Down**: less code to work on.  tramp3d 378 to 24 G by optimizing callees first (`ddb26eec12`); C inlined on VIR; on the branch, a smaller first round (-0.61 G, the largest single step).
- **Not worth it**: skipping rows by a fact of the function (-0.95 %, not built); caching the loop forest (0.7 % in all); skipping loop passes without a loop (0.1 to 0.2 %).

### The branch's findings

Stockfish, 23 files, AVX2, `-O2`, whole command.  Each line RECORDED in the commit, hashes as of this morning (the branch was rebased at 10:45):

| Change | G |
|---|---|
| passes with nothing left to do are not run again | 22.661 to 22.317 |
| a function is only made small before it is inlined | 22.204 to 21.591 |
| operand walk is a mask and a pointer (the walk was 1.4 of the back end's 6.6) | 21.591 to 21.118 |
| canon's plain instructions in their own loop (canon a fifth of the back end) | 21.118 to 20.757 |
| pointers, library names, row names asked once (`virbuild_pass_row` compared 120 names a function) | 20.757 to 20.577 |
| nothing to inline, not weighed | 20.577 to 20.488 |
| literals, mnemonic prefixes by `strcmp` | 20.488 to 20.428 |
| canon: branches and parameters | 20.428 to 20.266 |
| chains of blocks joined first | 20.266 to 20.236 |
| frequencies, simplify, assembler mnemonics | 20.236 to 20.129 |
| `br` operand walk inline | 20.129 to 20.063 |

On SQLite the same work gave more: 20.65 to 15.72 G, 24 %, mostly with identical objects.  Much of what a rewrite would be credited with was had in one night in place.

## 4. Generated code: what was general, what was narrow

Instructions run against clang at the same level, geometric mean of the limits in `suite-speed.cpp` (MEASURED from the file; limits are a ratchet, so at or above the real ratio):

| Same 41 programs | `-O0` | `-O1` | `-O2` |
|---|---:|---:|---:|
| 28 Dec (first version) | 0.998 | 1.144 | 1.401 |
| now | 0.984 | 1.052 | 1.169 |

All 45 now: 0.983, 1.044, 1.148; at `-O2` 26 are over 1.10 and 5 at or under 1.00.  Worst: constant folding 1.94, `enc-rc4` 1.58, `chomp` 1.44, TSVC LinearDependence 1.44.

**General, with evidence on more than one program**

| Change | Evidence (RECORDED) |
|---|---|
| callees optimized before inlining `ddb26eec12` | tramp3d text 8.3 to 1.2 MB; simdjson |
| alias classes for C++ `e4be69e9ca` | tramp3d 1.7 to 1.3 times clang's cycles; zlib work before it |
| `merge-blocks`, cold blocks | ten V8 files 1.84 to 1.68, later 1.49 to 1.45 times clang's instructions |
| tables from `switch` (`data`) | 1.45 to 1.37, `elements` 1.44 to 1.29; deleted C's own version |
| `memcpy` of few bytes inline, atomic orders, LLVM's inline rules | calls 2.32 to 1.20 in ten V8 files together with others |
| pushes for saved registers | text -5 % in three V8 files |
| library lowering folds while building | every front end, `-O0` -13 % to compile |

Ten V8 files went 1.86 to 1.28 times clang's instructions in one to two days of CA1 to CA3 (28 to 29 Dec).

**Narrow, replaced or reverted**

| What | Lived | Why it went |
|---|---|---|
| `slot-lanes` (375 lines) | hours, 24 Dec | `promote` did it: 4 of 95 Skia files changed |
| `pair-loads`, `slot-halves` | 5 days | into `promote` |
| `float-pairs`, `loop-pairs`, `pair-compares`, `load-sums` | 1 to 5 days | into `slp`, whose lines went 1,266 to 2,452; SQLite compiles 0.9 % cheaper.  `load-sums` changed one program |
| `field-masks`, `split-conditions`, `unlikely-arms` and smaller rules | 1 day | left out alone, at most 0.5 % of CPython and nothing elsewhere (`9a58227585`, `7aea3381ef`) |
| seldom calls save registers | 1 day | fewer instructions, **1.0 % more cycles** in CPython (`388f81d6be`) |
| many allocator rules on SQLite | November | "three rules tried without measurable gain", dominated by noise (old PLAN-vir.md) |

Instruction counts alone accepted changes that cycles rejected, in CPython (`388f81d6be`) and before on SQLite ("about 1 % slower SQLite, despite fewer" instructions, old PLAN-vir.md).

**Gaps now** (RECORDED): V8 files 1.16 to 1.77 by limit; frame accesses 1.95, moves 1.51 (CA3); CPython 4 % behind clang over 37 programs, level with `-flto`; index-cpp 1.13 times clang, 1.09 GCC (STATUS.md);
SQLite `speedtest1` 1.03 times clang's cycles and 1.05 instructions at `-O2` by PLAN-c-lowering.md's table (1,698 / 1,655; 5,289 / 5,031), **so the owner's 1.05 limit in cycles looks met there**, though DECISIONS.md still says "open, 1.094", STATUS.md "not reached".
arm64: 28 of 154 rows were x86-64's alone (#2274) and no speed numbers exist.

## 5. Churn

- 3,889 of 14,063 non-merge commits (28 %) touch code generation, front ends' lowering to it included (MEASURED, by path, tests excluded).
- Only 142 of those subjects say fix, wrong, bug or crash.  Our subjects describe the new behaviour, so this undercounts badly; no fix share can be drawn from it.

| Commits | File | State |
|---:|---|---|
| 399 | `vir-build/function.cpp`, in **10 days** | 17k lines, split 12-18, dead 12-25 |
| 303 | `sema/lower/lowering.cpp` | alive |
| 296, 286 | `emit/definitions.cpp`, `emit-internal.h` | dead 12-25 |
| 262 | `codegen/vir/pass-table.cpp` | alive: each pass and each order problem passes here |
| 235, 194 | `arch/x64/vir/instructions.cpp`, `function.cpp` | alive |
| 189, 176, 166 | `lower-call`, `lower-value`, `walk/expression` | dead today |
| 175 | `arch/x64/codegen/print.cpp` | alive |
| 140 | `vir/pass/simplify/` (directory) | alive, moved twice |
| 107 | `vir/register-allocation.cpp` | now split |

Three of the ten most changed files are deleted, and 6 of the 17 most changed (1,512 file changes): work on a layer about to be replaced.

- **Order of passes.**  18 rows run `simplify` and 5 `promote` (MEASURED on main).  Plans name rows that exist only since an earlier one stood too early: five shape tests failed when a second reduction was left out (CA5); hoisting in front of the vectorizer made 625 or 782 M instructions of 619 M (CA5); the pre-IR passes had to be ported from the last backwards to keep their order (memory `vir-port-order`).
- **Fix-after-fix.**  `ae7b7f245f` (liblzma: outputs of a multi-result instruction) is the commit most named by later ones, with checks, a plan (PLAN-invariants.md) and bisecting after it.  `pair-loads` had five defects found by one review the day it was made (`038a52a284`).  Inlining limits were changed in at least six steps from 11-12 to 12-31, one of which took V8's `d8` from 47.5 to 75.5 MB of text because the ten measured files did not show it (CA8).
- **Abandoned with reasons**: packed stencil tables (`ebfae3e2ac`, base64 not wanted in source); 128-bit leaves (`73a5dbe9cb`); vectorizer at `-O2` held by the owner (#1069); PGO of `v++` (owner); instruction-level skipping of rows; typed pointers in the builder (below).
- **Pull requests**: 534 of 1,898 have a code generation word in the title, 478 merged, 55 closed unmerged (MEASURED, by word; many closed ones landed in batches, so this is not a failure rate).  Issues by the same words: 55 open of 66.

## 6. What works and must survive

| Mechanism | Evidence |
|---|---|
| VIR's text form, parser, printer | 2,923 files in `src/test/vir`; every pass tested alone |
| Shape tests | 580 files `asm-shape`, 141 `vir-shape`.  Five of them showed rows out of order (CA5) |
| Interpreter, `vir-equiv` | found a counter's width (`17ff080d49`); refuses a row that no function shows right (`d582309017`) |
| Random functions, `vir-random`, `vir-slots`, `asm-random` | splat lanes (`2055a96282`), shifted zeros 1 in 60,000 (`0a67e466ea`), reload over an index (`d70bba81d9`), `asm goto` (`588ce303e7`, `0690abcb58`) |
| Verifier and operand checks in every build | refused wrong VIR of a switch's lost cases (`2b14f71f6d`), half-word selects (`305d4a8c36`), a pure call with its result in memory (`729cab4053`) |
| Allocation checker in every compile | a refusal is an error, not wrong code; but **silent on liblzma** as it shared the allocator's view (PLAN-invariants.md class C) |
| Byte-identical objects as the test of a refactoring | 1,274 objects (`416def7af0`), all of the branch's steps; it is what made speed work safe |
| Real programs | found what suites did not: V8's `mjsunit` a switch over a pointer, PostgreSQL a load taken for dead (`bcfd7f95f0`), the kernel five at L3 |
| Ratchets `vtest speed`, `code-size` | the table in section 4 |

Count only (another agent classifies): 263 entries in CODEGEN-miscompiles.md, 126 dated 24 and 25 Dec, the days the log began.  By text search about 79 were found by review and about 5 by random programs; 9 name `vir-equiv` under "why nothing caught it" (the log asks that the interpreter run the target's operations).

## 7. Decisions that bind a rewrite

- **Binding**: VIR for everything, no fallback; speed of compiling and of the code are both selling points, beat clang and GCC, parity is not the end; C++ typed strictly, no container of the library, nothing that allocates; no second implementation of a concept; a pass helps two unrelated programs (CA rule 1); what generalizes deletes what it replaces; every change has a test that fails without it; no PGO of `v++`; no off switch for what clang always does; no exception lists or baselines; refactorings cut lines; memory at most clang's; only the owner merges; plans' larger pieces in one PR (#2365).
- **Open**: whether "VIR may cost 2 to 3 %" still binds (DECISIONS.md: "open").  The move of 8 Dec alone cost +58 % after its fixes.
- **Out of date**: DECISIONS.md's 1.05 row and "C's walker" in AGENTS.md.
- **Decided, not carried out**: one operation table per CPU, read by passes, printer and encoder (arm64 still expands twice, #2154); `strcmp` on mnemonics is the same debt on x86-64; stencils (#2116); passes of x86-64 only in `arch/x64/vir` (#2072); passes through `vir::emit` (#2197); IC2 to IC4; formal checks of VIR (after C++).
- **Carried out late**: C's walker, 24 days; moving arm64's emitter, 20 days.

## 8. Pain points, ranked by evidence

| | Pain | Evidence |
|---|---|---|
| 1 | Cost per pass times number of passes, with no gate | SQLite 11.2 to 24.3 G in six days; gate deleted 12-15; +58 % still left from 8 Dec when work was paused |
| 2 | Work on layers about to go | 6 of the 17 most changed files are deleted; exceptions and Windows written for emitters that went |
| 3 | Facts outside the structure: operands read by hand, records as text, liveness that is not recorded | 29 rows in "What the entries ask for", 19 of them plainly "open"; liblzma; today's `calloc` |
| 4 | Passes that depend on order and on one front end's shapes | 23 rows of two passes; five passes changed for #2365 |
| 5 | Narrow passes | 14 files dead within 8 days; a cleanup step (CA6, CA9) needed |
| 6 | Allocation and what it is given | 107 commits; stopped at 1.95; the rest is in slots and inlining |
| 7 | Target selection after allocation and adjacent only | review 25 Dec; arm64's `opt.cpp`, 50 commits |
| 8 | arm64 behind and unmeasured | #2274, 28 x86-64 rows |

## Claims of the proposed plan

`prior/PLAN-codegen-rewrite-proposed.md`, claims in my area.

| Claim | Verdict | Evidence |
|---|---|---|
| "A dozen changes in a week of profiling took the back end from 8.5 to 6.0 G" | **PARTLY** | The sizes hold: log says 8.66 G, and the steps sum to -2.5 to -2.6 G, so 6.1.  11 commits, near a dozen.  **Not a week**: author times run from 01:09 to 10:38 on 2 Jan, 9.5 hours (earlier profiling is not in the log) |
| "each worth 0.3 to 3 %" | PARTLY | 0.15 to 2.8 % of the whole command; up to 7 % of the back end |
| "the profile is flat now" | NOT CHECKED | against it: three of the last four steps, this morning, still gave 1.3, 1.3 and 3.8 % on SQLite |
| Editing in place could save at most 0.37 G | NOT CHECKED | same size as our old bound: 6 % of a V8 file for a perfect suffix canon (PLAN-vir-incremental-canon.md) |
| Levels hardly differ | CONFIRMED | SQLite 15.52 and 15.72 G (MEASURED); `-O3` is +11 % there, not 4 |
| C, C++ and Rust all come through `FunctionBuilder` | CONFIRMED | #2365 |
| `promote` has 5 rows, `simplify` 17, 164 rows | PARTLY | main: 5, 18, 170 by my count of the table |
| A cache of loops was not worth it alone, 0.7 % | CONFIRMED (RECORDED) | CA5 |
| Frame accesses 1.95 times clang's | CONFIRMED (RECORDED) | CA3 |
| Small rules are lost, each row checked against tests | supported | five shape tests fell to one left-out round |

**Its ideas against what was tried here**

| Idea | Tried? | Result |
|---|---|---|
| Value keeps its number, ordered list per block | rejected on paper, 12-18 | "Rewrites the IR core, the interpreter, both lowerings, the allocator and every pass ... Not for a 10 % cost."  The premise was the sweep alone, not the number of visits, so it does not settle the new question |
| Incremental canon | IC1 done, 12-27 | -1.9 % SQLite, -1.3 % C++.  Keeping predecessor lists gave 1.3 more, not landed: one pass read stale lists.  IC2 to IC4 never built; bound 6 % |
| Uses kept with the value | **never built** | VIR's plan said "No use lists" from day one.  So the plan is right that it is its largest unknown |
| Locals as values straight from the builder | **yes, twice, and removed** | Braun's SSA on the pre-IR, 11-12 to 12-16; the walker's locals until today.  PI1: slots plus `promote` cost +0.2 % text once loads had types (7.6 % before).  #2365: slots only is 3.5 to 4.3 % **cheaper** to compile SQLite above `-O0`.  Confounded: the library folds more too.  But nothing here shows values from the builder to pay |
| Typed indexes | sema: yes, reverted in hours, later done | `57d5b121d7` reverted by `69280575d8`, 4 Dec: "a handle is only syntax", records mattered more; owner asked for handles again 17 Dec; sema2 was built on them |
| Typed operations | half done | `vir::emit`, `Ref<T>`.  Typed addresses in the builder gave over 200 errors, nearly all types known at run time only (11 Dec); dropped |
| One owner of loops | done without a cache | CA5: one `LoopFinder`; strides, steps, constants shared |
| One analysis of memory | partly | P5 made `vir/alias.cpp` and one pass for several; the plan still counts 7 files that ask |
| Simplifier with a list of work | not found as tried | nearest: trivial parameters by worklist (`887a88efdc`, 11-13), good there |
| Allocator split by block frequency | partly tried | `block-frequency.cpp` steers store placement and loops with calls: 2.14 to 2.01.  Weighing whole functions: four thresholds gave 46,746, 45,701, 45,725, 45,717 accesses.  CA3 concludes that what is in slots and how much is alive is the cause.  **Full splitting was not tried**, but this is evidence against expecting much from it alone |
| Old and new beside each other with translations | no precedent | our side-by-side periods used fallback per function.  None translated both ways, and none ran while 80 commits a day landed |

**Two back ends through N6.**  Commits a day on main touching `src/vir`, `src/codegen`, `src/arch`, without merges (MEASURED):

| 24 | 25 | 26 | 27 | 28 | 29 | 30 | 31 | 1 Jan |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 153 | 89 | 35 | 164 | 70 | 80 | 58 | 39 | 35 |

Mean about 80 in these nine days, 49 since 4 Dec, but 1 a day on 19 to 21 Dec, so a quiet period is possible.  In those nine days 135,000 lines were added there and 56,000 removed.
The plan freezes new *optimizations* in the old half from N3; fixes continue, and the miscompile log alone gained 9 to 31 entries a day since 26 Dec (all kinds).  The open #2406 (32 commits, already in conflict) shows what a few days beside main cost.

## What this implies

1. Put a compile-cost gate back before any structural work; the doubling happened without one (section 3).
2. The end of the old half needs to be a step with a date; 12 hours against 3 weeks (section 2).
3. A trial with limits to land and to stop, set first, worked in #2365 and should decide here too.
4. Redo the baseline after the branch lands: a quarter of SQLite's cost went in one night without a new design.
5. The number of visits, not canon alone, is what in-place work did not reach; that is the real case for a new representation.
6. Do not take values from the builder as a given: history says slots plus `promote` was cheaper.
7. Measure use lists first: the one idea with no record here.
8. Machine records, one table per CPU and no text are decided, asked for by most open rows of the miscompile log, and independent of a new VIR.
9. Keep text form, interpreter, `vir-equiv`, shape tests and object identity running against both halves from the first day; add the kernel and the ports early, as they found what suites did not.
10. Judge code by cycles on several programs beside instructions; twice the count misled.

## Gaps and doubts

- RECORDED numbers are not checked.  The SQLite series mixes versions (3.50.4, 3.55.0), builds of `v++` and days: 6.7 G on 8 Dec and 11.7 on 15 Dec are **not** shown to be one growth, and I did not find what lies between.
- I found no sign of a compile-cost gate after 15 Dec by searching the test lists and workflows; `sema-growth` tests growth of time, not cost.
- File churn follows renames, but git skipped its full rename search in some large commits; counts of moved files are lower bounds.  Row counts come from a pattern over the table.
- "Found by review" and "random" are text searches over the log's entries, which cover front ends as well; the classifying agent's numbers win.
- The speed limits are ceilings in instructions, not measured times, and were raised and lowered by hand.
- The 9.5 hours are author times after a rebase; profiling before the first commit would not show.
- No plan gave dates, so planned against actual duration could not be answered in days.
- arm64's generated speed has no history at all: nothing to judge.
