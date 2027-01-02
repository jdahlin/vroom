# 03. What clang, GCC and MSVC run, and what each pass is worth

Date 2027-01-02. T = R/build/research/tmp/03-clang-gcc-msvc-passes/ (raw outputs, scripts, pipelines). Tools: Ubuntu clang 23.1.6,
GCC 15.2.0, cl 19.52 (14.52.37025) under Wine; LLVM source 4dc42a5c4a (2026-12-03). "G" = 10^9 user instructions
(`perf stat -e instructions:u`). SQLite = amalgamation 3.50.4; search.cpp = Stockfish's, SSE4.1.
v++ numbers are from the branch claude/optimizer-2g-efa990 (without #2365), not main.

## Summary

1. LLVM `-O2` names 114 IR passes, 82 distinct; SimplifyCFG and InstCombine 8 times each, SROA and LICM 4. Code generation adds 115 (112 distinct). GCC has 282 rows on. vroom has 170 rows over 109 registered passes: **the count is not what is unusual; the granularity is**.
2. Ablation: an inliner and **four passes (SROA, EarlyCSE, SimplifyCFG, InstCombine)** in front of LLVM's full code generator are within 4.5% of `-O2`'s cycles at 52% of its cost (four small programs).
3. No other single IR pass but the inliner (+32% cycles) costs more than 7% when removed; many cost nothing, because others cover for them.
4. The machine half is worth as much: a fast allocator +65% cycles, no tail duplication +12.5%, no block placement +7.9%, no coalescing +6.4%.
5. `-O1` as a third of `-O2`: clang does **not** have it (77 to 78%), GCC's `-O1` is 41 to 55%, GCC's `-Og` 26 to 31%. vroom's is 99%.
6. LLVM stopped InstCombine's fixpoint: about 4% of compile time for 0.04% of cases. Going back costs +13% of the IR pipeline on SQLite.
7. MemorySSA is cheap to build (0.27 G on SQLite) and dear to ask: GVN on it costs **2.2 times** GVN on MemDep (10.1 against 4.6 G).
8. Unifying everything has a poor record: NewGVN is off after ten years, Cranelift's e-graph costs 7 to 8% compile time for about 2% speed, V8 left sea-of-nodes, where only 1 visit in 20 changed anything.
9. Replacing many narrow parts by one with a good base has a good record: MSVC's loop optimizer went from 15,500 to 5,750 lines, 2.5% faster to compile, 23 bugs gone.
10. 92% of vroom's pass runs on SQLite at `-O2` change nothing (LLVM: 81% on deflate.c), and 47 of the 153 rows that ran never changed anything.

## 1. LLVM

MEASURED: `opt -passes='default<O2>' -print-pipeline-passes`, `clang -O2 -mllvm -debug-pass=Structure` (T/pipe-N.txt, cg-*.txt).

| | -O0 | -O1 | -O2 | -O3 |
|---|---:|---:|---:|---:|
| IR passes named / distinct | 9 / 9 | 95 / 68 | 114 / 82 | 117 / 85 |
| Code generation x86-64: transforms / analyses | 57 / 22 | 115 / 94 | 115 / 94 | 115 / 94 |
| Code generation arm64: transforms / analyses | 52 / 28 | 122 / 118 | 124 / 119 | 127 / 126 |

(The split into transforms and analyses is by name, by a script; +-3.)

Order at `-O2`, IR:
- **Early, whole unit**: forceattrs, inferattrs, {lower-expect, simplifycfg, sroa, early-cse}, ipsccp, called-value-propagation, globalopt, {mem2reg, instcombine, simplifycfg}.
- **Per strongly connected component, callees first** (repeated up to 4 times when a call becomes direct): inline, function-attrs, then per function:
  sroa, early-cse(memssa), jump-threading, correlated-propagation, simplifycfg, instcombine, aggressive-instcombine, libcalls-shrinkwrap,
  tailcallelim, simplifycfg, reassociate, constraint-elimination, loops {instsimplify, simplifycfg, licm, rotate, licm, unswitch},
  simplifycfg, instcombine, loops {idiom, indvars, deletion, full unroll}, sroa, vector-combine, mldst-motion, **gvn**, sccp, bdce, instcombine,
  dfa-jump-threading, jump-threading, correlated-propagation, adce, memcpyopt, dse, licm, simplifycfg, instcombine.
- **Late**: deadargelim, globalopt, globaldce; loops {rotate, deletion, interchange}, distribute, **loop-vectorize**, load-elim, instcombine,
  simplifycfg (now with lookup tables and sinking), **slp-vectorizer**, vector-combine, instcombine, unroll, sroa, instcombine, licm, loop-sink,
  instsimplify, div-rem-pairs, mergeicmps, expand-memcmp, tailcallelim, simplifycfg.
- `-O1` lacks gvn, dse, both jump-threading and correlated-propagation passes, constraint-elimination, aggressive-instcombine and slp; its loop vectorizer does only forced loops.
- arm64 runs the same IR passes.

Order of code generation at `-O2`, x86-64: LSR, constant hoisting, CodeGenPrepare; SelectionDAG; early tail duplication, stack colouring, early
if-conversion, machine combiner, cmov conversion, machine LICM, CSE, sinking, peephole, LEA and call-frame optimization; PHI elimination, two-address, coalescer,
scheduler, **greedy allocator**, stack slot colouring, copy propagation, machine LICM; shrink-wrapping, prologue, branch folding, tail duplication, copy propagation,
post-RA scheduler, block placement, execution domain, false dependencies, fix-ups of byte, LEA and vector constants.
arm64 adds: type promotion, constant promotion, global merge, conditional compares, condition optimizer, load/store pairing, redundant copy elimination, branch relaxation, outliner.
**clang's `-O1` and `-O2` run the identical list of x86-64 code generation passes**, which is why `-O1` saves so little.

`-O0`: x86-64 uses FastISel with SelectionDAG as fallback, arm64 uses GlobalISel; then PHI elimination, two-address, fast allocator, prologue, printer.

**Analyses are computed again, not kept.** MEASURED on zlib's deflate.c (`-debug-pass-manager`): 2,901 pass runs; dominators computed 173 times, loops and alias
analysis 143, ScalarEvolution 98, MemorySSA 81. Each is valid until a pass does not say that it kept it. Cheap enough: all analyses are 0.54 s of the 11.0 s of passes for
SQLite, MemorySSA 37% of that (T/tr-clang-sq-2.txt, CPU time). `LastRunTracking` skips a pass whose input did not change; RECORDED 0.5%
([Popov 2025](https://www.npopov.com/2025/01/05/This-year-in-LLVM-2024.html)).

## 2. GCC

MEASURED: `gcc -O2 -fdump-passes`, rows that are ON (T/gcc-pass-N.txt); order in [passes.def](https://raw.githubusercontent.com/gcc-mirror/gcc/releases/gcc-15/gcc/passes.def).

| | -O0 | -O1 | -O2 | -O3 |
|---|---:|---:|---:|---:|
| All / tree (SSA) / IPA / RTL | 145 / 82 / 15 / 28 | 231 / 143 / 18 / 49 | 282 / 171 / 22 / 68 | 289 / 177 / 22 / 69 |

(The rest are bookkeeping rows. `-fdump-passes` shows gates, so `-O0` lists rows that do nothing.)

- Repeats at `-O2`: dce 8, ccp 5, fre 5, dse 5, copyprop 5, forwprop 4, phiopt 4, lim 4, dom 3; vrp, threading, reassoc, sink twice. Same habit as LLVM: small clean-ups between large ones.
- **Two IRs.** Tree SSA holds the machine-independent half, RTL the rest: cse, fwprop, gcse, if-conversion, loop invariants, **combine** (merges 2 to 4 instructions and asks the machine description), late-combine, IRA (colouring) and LRA (reload), post-reload cse, ree, cmpelim, shrink-wrap, peephole2, regcprop, bbro, sched2. On x86-64 the first scheduler (sched1) is off, sched2 on.
- **match.pd**: 11,490 lines, 837 `(simplify` (MEASURED on releases/gcc-15), from which two matchers are generated, for trees and for GIMPLE (its header). One set of rules, several callers; GCC shares **rules**, not one pass.
- Differences from LLVM: GCC value-numbers often and early; ivopts is an IR pass (LLVM's LSR is in code generation); store-merging, bswap, strlen, slsr, tail merging and if-to-switch are passes of their own, as ours are.

## 3. MSVC

Public (RECORDED):
- 2016, [new optimizer](https://devblogs.microsoft.com/cppblog/new-code-optimizer/): SSA framework added beside the old one; peephole rules, known bits, value numbering. Compile time +-2%. Checked with Alive, over 15 M Csmith programs, and all 250 M expressions of three instructions.
- 2026, [14.50 and 14.51](https://devblogs.microsoft.com/cppblog/c-performance-improvements-in-msvc-build-tools-v14-51): the SSA loop optimizer replaced one that matched expressions by text hash and took 3 to 5% of compile time rebuilding its data. 15,500 lines became 5,750; 23 bugs gone; throughput +2.5%; no intended change of speed. A new SLP pass; SROA extended from 32 to 64 bytes.
- Switches that are undocumented but named by Microsoft: `-d2SSAOptimizer-`, `-d2UndefIntOverflow-`.

MEASURED here: `/Bt` and `/d2cgsummary` work; `/d2SSAOptimizer-` is accepted. `/d2cgsummary` gives time per function, **not per pass**. For SQLite (one pinned CPU under Wine, so only ratios count) code generation took 0.43 s at `/Od`, 10.2 s at `/O1`, 17.8 s at `/O2`: `/O1` is 57%.
Strings in c2.dll name phases: "Construct SSA (precolor)" and "(postcolor)", "SSA PatternOpt/Peeps Lowered (postcolor)", "SSAopt CFG - hoisting / sinking / combine blocks / factor compare". INFERRED: SSA is built again after register allocation and the same rules run there.

**Not public**: pass order, the number of passes, time by pass, the allocator, how the old (UTC) and SSA halves share the work.

## 4. Time by pass

MEASURED, one run each, `-ftime-report`. The wall clock was disturbed by other jobs, so CPU time for clang; GCC reports wall time.

| clang | SQLite -O0 | -O1 | -O2 | search.cpp -O0 | -O1 | -O2 |
|---|---:|---:|---:|---:|---:|---:|
| Front end | 40% | 4% | 4% | 77% | 48% | 40% |
| IR generation | 17% | 2% | 2% | 7% | 5% | 4% |
| Optimizer | 3% | 50% | 54% | 1% | 27% | 35% |
| Machine code | 40% | 44% | 41% | 15% | 21% | 20% |

Share of all passes, IR and machine together (SQLite `-O2` CPU / search.cpp `-O2` wall):
instruction selection 14.3 / 13.9, **InstCombine 11.9 / 13.6**, greedy allocator 5.3 / 4.3, GVN 5.3 / 3.5, inliner 4.4 / 6.6, SimplifyCFG 3.2 / 3.1,
jump threading 2.4 / 1.9, SLP 2.3 / 2.8, EarlyCSE 2.0 / 2.5, LSR 1.8 / 1.7, scheduler 1.6 / 1.9. **The rest is a long tail under 2% each.**
InstCombine is 21% of the IR passes at `-O2` and 28% at `-O1` (SQLite). In selection, the DAG combiners are 45% of the time.

GCC `-O2`, SQLite: dominator optimization 5%, IRA 5%, live registers 5%, VRP 3%, sched2 3%, threading 3%, PRE 3%, combine 3%, CSE 3%, CCP 2%, FRE 2%, LRA 2%. Flatter still.

Whole compiles, G:

| | syntax only | -O0 | -Og | -O1 | -O2 | -O3 |
|---|---:|---:|---:|---:|---:|---:|
| clang, SQLite | 2.94 | 6.95 | 64.4 | 58.5 | 74.8 | 81.5 |
| gcc, SQLite | 2.03 | 21.1 | 33.6 | 52.4 | 123.9 | not run |
| v++ (2g branch), SQLite | 0.53 | 3.14 | | 15.7 | 15.9 | 16.7 |
| clang, search.cpp | 4.90 | 6.18 | 9.99 | 9.51 | 10.8 | 12.5 |
| gcc, search.cpp | 4.07 | 7.79 | 7.77 | 10.7 | 16.1 | 19.9 |

v++ at `-O2` uses 21% of clang's instructions on SQLite. Clang is no speed target for the back end; FTLC is.

## 5. What passes are worth

Published: little. An LLVM forum question in March 2026 for a leave-one-out study of the default pipeline [got no answer](https://discourse.llvm.org/t/quantitative-data-on-the-individual-contribution-of-llvm-passes-to-runtime-performance/90312).
[STABILIZER](https://people.cs.umass.edu/~emery/pubs/stabilizer-asplos13.pdf) (ASPLOS 2013, LLVM 3.1, SPEC 2006): `-O2` is a significant gain over `-O1`; `-O3` over `-O2` cannot be told from noise.

MEASURED (T/abl/abl.py, outA.txt, out2.txt): zlib 1.4 (C; compress and inflate 3 MB), sim (C; dynamic programming), stepanov_container (C++ containers), smallpt (C++ floats), the last three from
llvm-test-suite. All occurrences of a pass are taken out of `default<O2>`; then `llc -O2`. Geometric means; best of 2 or 3 runs; the baseline's own repeat moved by 1.1% in cycles, smallpt alone by 3.8%.

| Left out (IR) | Instr. | **Cycles** | Compile | Largest single effect, cycles |
|---|---:|---:|---:|---|
| inline | +48% | **+32%** | -12% | stepanov +93% |
| simplifycfg | -1% | **+6.6%** | -2% | sim +22.5% |
| instcombine | +2% | **+5.3%** | -5% | smallpt +12.7% |
| sroa | +2% | +2.9% | +1% | sim +5% |
| sroa and mem2reg | +2% | +0.5% | **+5%** | text +4.3% |
| indvars | +2% | +1.5% | -2% | sim +2.9% |
| jump threading (both) | +3% | +1.4% | 0 | smallpt +6% |
| licm | +2% | +0.9% | -2% | zlib +2.9% |
| loop-vectorize | +1% | +0.8% | -2% | zlib +3.3% |
| gvn; gvn and early-cse | +1% | +0.1%; +0.5% | -5%; -2% | sim +3.6% (both) |
| loop-rotate, loop-unroll, loop-unroll-full, correlated-propagation, memcpyopt, dse, sccp, adce, reassociate, loop-idiom, unswitch, constraint-elimination, vector-combine, tailcallelim, globalopt | 0 to +2% | -0.2 to +0.7% | -6 to +1% | noise |
| slp-vectorizer | 0 | **-4.7%** | -3% | smallpt -16%: SLP makes it slower |

| Left out or replaced (machine) | Instr. | **Cycles** | Text |
|---|---:|---:|---:|
| fast allocator for greedy | +111% | **+65%** | +97% |
| basic allocator for greedy | +4% | **+12%** | +4% (all of it smallpt, +54%) |
| tail duplication | 0 | **+12.5%** | 0 (stepanov +45%, sim +9%) |
| block placement | 0 | **+7.9%** | -4% |
| coalescing of copies | +20% | **+6.4%** | +9% |
| CodeGenPrepare | +2% | +1.0% | +7% |
| peephole | +7% | +0.6% | +2% |
| LSR, scheduler, post-RA scheduler, machine LICM, CSE, sinking, copy propagation | 0 to +2% | -0.4 to +0.2% | 0 |

Built up from nothing, each with `llc -O2`:

| IR pipeline | Instr. | **Cycles** | Compile | Text |
|---|---:|---:|---:|---:|
| mem2reg alone | +72% | +55% | -50% | +30% |
| inline, sroa | +9% | +10% | -47% | +14% |
| **... early-cse, simplifycfg, instcombine, once each** | +10% | **+4.5%** | **-48%** | +9% |
| ... loop-rotate, licm, gvn, dse, and simplifycfg and instcombine again | +9% | +3.3% | -36% | +11% |
| ... indvars, full unroll, sroa, both vectorizers, unroll | +6% | 0.0% | -15% | +20% |
| `default<O1>` | +5% | +6.3% | -17% | -2% |
| `default<O3>` | 0 | +1.7% (noise) | +2% | +4% |
| `-O0` throughout | +173% | +101% | -75% | +79% |

What this says and does not: these programs are small and loop-heavy; they say nothing about code like V8's, where size counts. Leaving one pass out understates it: without SROA, EarlyCSE, GVN and LICM still turn most memory into values. "Instructions" and "cycles" disagree for layout, so **neither of the two largest layout effects is visible in an instruction count**.

## 6. Structural lessons

| Lesson | Evidence |
|---|---|
| Do not iterate to a fixpoint | [Popov, 2023](https://developers.redhat.com/articles/2023/12/07/how-single-iteration-instcombine-improves-llvm-compile-time): about 4% end to end; another round was needed in 0.04% of cases, and 22.3% ran one only to confirm. Same later in GlobalISel's combiners and the SelectionDAG ([Engelke, 2025](https://www.llvm.org/devmtg/2025-04/slides/technical_talk/engelke_faster.pdf), slide 10) |
| The limit is rewriting step by step | Engelke, slide 15: "LLVM's fundamental performance problem: incremental IR rewriting" |
| Dense numbers and arrays, not hash maps | Block numbers: about 1.2% (Popov 2025); Engelke, slide 3 |
| Passes that do nothing still cost | 15 to 20 IR passes in front of selection at `-O0`, most without work (slide 7); merging them is the stated goal |
| A general machine instruction is dear | `addOperand` and use-def lists of registers named as the cost (slide 8); GlobalISel still 47% slower than FastISel (slide 11); building gMIR directly saves 27% ([Stadler, 2024](https://llvm.org/devmtg/2024-04/slides/TechnicalTalks/Stadler-FasterCompilation-With-GlobalISel.pdf)) |
| Debug values in the instruction list were a mistake | Debug records: about 4% for the switch, about 10% for `-g` with LTO (Popov 2025) |
| An IR must not say one thing in two ways | [Popov, 2021](https://www.npopov.com/2021/06/02/Design-issues-in-LLVM-IR.html): typed pointers, typed GEP ("a couple percent" of compile time on offsets), constant expressions ("one of the most common sources of infinite loops") |
| Small things add up if tracked | The [tracker](https://llvm-compile-time-tracker.com) counts instructions, as we do; changes of 0.1% are visible ([2020](https://www.npopov.com/2020/05/10/Make-LLVM-fast-again.html)) |

Miscompiles:
- `undef`: [Alive2](https://web.ist.utl.pt/nuno.lopes/pubs/alive2-pldi21.pdf) reported 47 LLVM bugs; today it finds 136 in LLVM's own tests, 25 of which (18%) exist only because of `undef` ([PLDI 2026](https://web.ist.utl.pt/nuno.lopes/pubs/byte-type-pldi26.pdf), footnote 1). Poison with `freeze` is the lesson learnt.
- Alive found 23 bugs in InstCombine's rules (from a search result's quotation; the paper was not opened).
- Of optimization bugs, 57% (GCC, 8,771 studied) and 61% (LLVM, 1,564) are wrong code; loop optimizations are the most error-prone group (Zhou et al., JSS 2020, abstract only).

Fast back ends (all RECORDED):

| | Against | Compile | Code |
|---|---|---|---|
| [TPDE](https://arxiv.org/pdf/2505.22610), one analysis and one code pass | LLVM `-O0` back end, x86-64 / arm64 | 12.2x / 19.0x faster | speed +-9%, text +43% / +49% |
| TPDE on `-O1` IR | LLVM `-O1` back end | 85.8x / 80.0x faster | 1.54x / 1.77x slower |
| Copy-and-patch (same paper) | LLVM `-O0` back end, x86-64 | 18.6x faster | 2.38x slower, text 4.44x |
| TPDE | Cranelift / its fast allocator | 4.27x / 2.68x faster | 1.64x slower / 1.31x faster |

With TPDE the back end is 2% of clang's `-O0` time (LLVM's: 15%), so the whole compile gains only 17%.

## 7. vroom against LLVM

MEASURED from `src/vir/pass-list.cpp` (109 registered) and `src/codegen/vir/pass-table.cpp` (**170 rows**; the architecture plan says 167, the proposed plan 164). `simplify` has 18 rows; `promote` and `trivial` 5; 32 rows run only if the one before changed something; 24 are for x86-64 only.
"Narrower" is judged from the files' headers and OPTIMIZATION.md, not by test.

| LLVM | vroom | |
|---|---|---|
| SROA, mem2reg | promote, slot-forwarding, aggregate-copy, slot-address-loads, vector-elements, merge-slot-stores, slots-around-calls, float-parameters | same ground, 8 passes; slots-around-calls is extra |
| InstCombine, InstSimplify, EarlyCSE, GVN | simplify (folding, value numbering and load forwarding in **one** dominator walk), common-values, tested-values, null-checks, joined-loads, branch-sink, constant-questions, integer-addresses, byte-order, const-calls | joined-loads is a part of PRE; no general PRE of values |
| AggressiveInstCombine, VectorCombine | byte-loads, lane-moves, vector-scalars, wide-logic | narrower |
| SimplifyCFG | join-blocks, condition-merge, if-conversion, switch-values, default-cases, dead-branches, early-returns, merge-blocks, assumptions | one pass there, 9 here |
| JumpThreading, CVP, ConstraintElimination | thread-branches, tested-values, redundant-extensions, jump-past-tests | narrower: **no value ranges, no facts from inequalities** |
| SCCP, IPSCCP | steady-parameters; unwritten-statics for variables | **missing** as a mechanism |
| BDCE, ADCE | demanded-bytes, dead-values, dead-params | bytes, not bits |
| DSE, MemCpyOpt | dead-stores, overwritten-stores, unread-stores, aggregate-copy, memory-calls | mostly frame slots and one block; narrower |
| Reassociate | sum-order, factor-sums, group-invariants | narrower |
| LICM, MachineLICM | hoist-loop-constants, -addresses, -loads, -values, sink-loop-stores, loop-carried-loads, loop-bases | one pass there, 7 here |
| LoopRotate, LoopSimplify | rotate-loops, guard-loops, separate-loops | same |
| IndVars, LSR, ScalarEvolution | widen-counters, narrow-parameters, pointer-inductions, induction-offsets, strided-indexes, falling-indexes, count-down, step-compare, scaled-tests | 2 passes on one analysis there, 9 here |
| LoopUnroll, full unroll | unroll, unroll-left, unroll-branches, unroll-counted, unroll-two, loop-entry-fold | same ground |
| LoopIdiom, LoopDeletion | fill-loops, delete-loops | same |
| LoopUnswitch | loop-states (a flag of two values) | general unswitching **missing** |
| LoopVectorize, SLP | vectorize, vectorize-rest, copied-fields, slp | see OPTIMIZATION.md |
| TailCallElim | tail-recursion | same |
| CodeGenPrepare | address-sink, address-clone, address-offsets, row-offsets, scaled-indexes, load-sink, increment-sink, shared-constants | 1 there, 8 here |
| SelectionDAG combiner and patterns | constant-division, multiply-steps, rotate-form, wide-products, carry-chains, carry-placement, float-extremes, lane-division, x86-operators, merge-stores, pair-stores, switch-tree, wide-stores, fused-chains | in LLVM these are **rules of selection**; here 14 passes, as we have no pattern matcher |
| Machine scheduler, MachineCombiner | none (load-sink and sum-order touch it) | missing; the scheduler's worth here: 0.2% |
| Tail duplication, block placement | dispatch-copies, place-blocks, cold-blocks, vir/layout.cpp | **tail duplication is missing** but for computed gotos |
| DeadArgElim, GlobalOpt, FunctionAttrs | unwritten-statics, kept-addresses | narrower |
| none found in LLVM | sorted-table, search-loops (LLVM vectorizes some early exits), loop-states, slots-around-calls | real extras, 4 |

Where a general mechanism covers several of our passes: **ScalarEvolution with LSR** (9 passes), **a selector with patterns** (14), **addressing-mode sinking in one place** (8), **SimplifyCFG as one driver of rules** (9), **LICM on one memory answer** (7). That is 47 of 109.

What the rows do on SQLite (MEASURED, `-O2 -fvir-passes=time -fvir-stats`): 189,005 runs, 15,084 changed something (**8.0%**). 47 of the 153 rows that ran never changed anything, half of the rows cost 6.7% of pass time.
Largest: thread-branches 8.4%, induction-offsets 7.1%, rotate-loops 5.7%, simplify 5.2%. **All simplify rows together are 20%.**
LLVM for comparison (deflate.c, `-print-changed=quiet`): 549 of 2,901 runs (19%) changed something.

## 8. Claims of the proposed plan

| Claim | Verdict | Evidence |
|---|---|---|
| One simplifier with a list of work does folding, value numbering, known branches, unused values and store forwarding, and replaces `simplify`'s 17 rows | **PARTLY** | *For*: GCC and Cranelift share one rule set; Cranelift's rules, GVN, LICM, DCE and load forwarding run in one pass, at parity with the separate passes in 2023. *Against*: (a) InstCombine has a worklist and is still LLVM's dearest IR pass; (b) LLVM has kept GVN, EarlyCSE and SimplifyCFG apart; NewGVN, the unified sparse form, is off: "nowhere close to production ready, both in terms of correctness and optimization parity" ([Popov](https://discourse.llvm.org/t/newgvn-gvn-pre-plans/84746)); (c) Cranelift now pays 7 to 8% compile time for about 2% speed, and keeping several versions of a value adds 0.1% ([2026](https://www.cfallin.org/blog/2026/04/09/aegraph)), with control flow still outside it; (d) ours already does folding, numbering and forwarding in one walk. 18 rows, 20% of pass time: the upper limit of the gain |
| A worklist, as it visits only what changed | **PARTLY** | Value numbering needs dominators' order; a list in any order does not give it. V8 found sea-of-nodes peepholes "about the worst visitation order you could get", one change in 20 visits; on a CFG in order one visit is usually enough ([V8](https://v8.dev/blog/leaving-the-sea-of-nodes)). InstCombine fills its list in reverse postorder and goes round once. INFERRED: an ordered walk, then a list only for what changed |
| Passes run only when there is something for them | **CONFIRMED** as a cost | 92% of runs change nothing. LLVM got 0.5% from skipping repeated runs; ours should be more, as our passes are narrower. But a skip needs a cheap, right answer to "is there anything" |
| A value knows its uses | **OPEN**; both choices ship | LLVM keeps lists (removing one encoding trick gained 1% of time for 2 to 3% memory, Popov 2020). V8's Turboshaft keeps an 8-bit saturating **count** (`operations.h:1003`). Nothing in Cranelift's `dfg.rs` keeps uses; a replaced value becomes an alias (`:554`). Machine-level use lists are named as a cost. No isolated cost of IR use lists found |
| One owner for each analysis; an edit says what it invalidates | **PARTLY** | One owner: yes, as in LLVM. By edit: LLVM invalidates by **pass**, computes dominators 173 times for deflate.c, and all analyses are 5% of its pass time. MSVC's old optimizer paid 3 to 5% for rebuilding. Our plan's own number for loops is 0.7%. This is for correctness and clarity, not speed |
| One analysis of memory answers which store a load sees | **PARTLY**; the riskiest claim | Table below. Building is cheap, queries are not, every pass has to keep it (the second loop pipeline does not: `PassBuilderPipelines.cpp:641`), and LLVM's GVN still defaults to MemDep (`GVN.cpp:1160`). DSE on it removed 46% more stores for +0.6 to 0.9% compile time at `-O3` ([RFC](https://discourse.llvm.org/t/rfc-switching-to-memoryssa-backed-dead-store-elimination-aka-cross-bb-dse/56221)) |
| `-O1` at a third of today's `-O2` (2.0 of 6.0 G; 2.0 and 4.0 G are the limits proposed) | **PARTLY** | See below |
| `-O3` costs 4% more than `-O2` | **CONFIRMED** | SQLite: 16.7 against 15.9 G, 4.8% without the front end. clang: 9% |
| `-O1` runs 94% of `-O2`'s passes | **CONFIRMED** | 173,063 of 189,005 runs, 92%; cost 99% |
| At most one run in nine ends in a structural edit | **CONFIRMED** in size | 8.0% changed anything (SQLite) |
| It is the number of visits that costs | **CONFIRMED** in part | Engelke: the same of LLVM. But thread-branches, induction-offsets and rotate-loops are 21% by themselves, more than all simplify rows |
| `-O3`'s scheduling for better code | **NO SUPPORT** here | Scheduler off: +0.2% cycles; post-RA off: -0.1% (x86-64, out-of-order, four programs) |
| An allocator that splits by frequency comes first | **CONFIRMED** in direction | Fast for greedy +65%, basic for greedy +12%. Global splitting is 85% of the time greedy's own timers show |

Memory analyses, MEASURED: `opt` on SQLite after inline, sroa, early-cse, simplifycfg, instcombine (about 247,000 lines of IR), instructions above an empty pipeline (2.15 G):

| | G | | G |
|---|---:|---|---:|
| dominators | 0.03 | early-cse / with MemorySSA | 0.44 / 0.73 |
| MemorySSA, built only (uses may be optimized later, on demand) | 0.27 | licm on MemorySSA | 0.65 |
| instcombine, 1 round / to fixpoint | 0.93 / 0.97 | dse on MemorySSA | 1.43 |
| simplifycfg | 0.19 | gvn on MemDep (default) | 4.57 |
| sccp | 0.52 | **gvn on MemorySSA** (experimental option) | **10.1** |
| adce | 0.18 | newgvn (on MemorySSA, no load PRE) | 2.12 |

InstCombine on code it has just cleaned still costs 0.93 G: **the visit, not the change, is the price**. In the whole pipeline a fixpoint costs 47.0 against 41.4 G (+13%).

Levels, cost without the front end, as a share of `-O2`:

| | SQLite | search.cpp |
|---|---:|---:|
| clang `-O1` / `-Og` | 77% / 86% | 78% / 86% |
| gcc `-O1` / `-Og` | 41% / 26% | 55% / 31% |
| MSVC `/O1` (time of code generation) | 57% | |
| v++ `-O1` | 99% | not run |

A half, as the plan's own targets have it (2.0 of 4.0 G), is GCC's `-O1`; a third is GCC's `-Og`. LLVM shows that it is possible: five IR passes cost half of the whole at +4.5% cycles, and its `-O1` is dear because its code generator is `-O2`'s.

## What this implies

1. Judge a rewrite by mechanisms, not by the number of rows: 170 rows are fewer than GCC's 282. Five general mechanisms cover 47 of our 109 passes (section 7).
2. `-O1` can be: inline, promotion, one ordered simplifier walk, CFG clean-up, then a real allocator and layout (section 5).
3. The simplifier: one rule set, one ordered walk, no fixpoint; it already is our most unified part and bounds the gain at 20% of pass time.
4. thread-branches, induction-offsets and rotate-loops deserve the first look, at 21%.
5. Keep layout high: placement and tail duplication are worth more cycles than any IR pass but the inliner, and instruction counts do not show them. We lack general tail duplication.
6. Selection by generated patterns removes the most passes (14), and match.pd and Cranelift's ISLE show that generated rules work.
7. Memory: one interface for the question, with limits on walks; do not assume that one sparse form is faster. Measure forwarding on it in the trial.
8. Measure use lists against use counts in the trial; no published number settles it.
9. Invalidate by pass or by edit, as is simplest to check; the saving is small either way.
10. No `undef` with many values in the IR; debug values outside the instruction list; one way to write an address.

## Gaps and doubts

- The ablation has four small programs and no large C++ one. Cycles were taken on a shared machine; take differences under about 2% as nothing, smallpt's under 4%.
- "Tail duplication +12.5%" is mainly one program (stepanov, +45%, same instruction count): a branch prediction effect of this CPU.
- GVN on MemorySSA is new and off by default; its 2.2 times may be unfinished work and not a law.
- No published leave-one-out study was found. Time reports are single runs on a busy machine.
- v++'s numbers are a branch's; the worktree it came from disappeared during this work, R/build/research/bin/v++ remains. Changed-run shares compare different files (SQLite and deflate.c).
- Web pages were read through a summarizing tool, except Engelke, Stadler, TPDE, Alive2 and the PLDI 2026 footnote, whose text was read directly. GCC's and LLVM's order of work inside a pass was not read in depth.
- MSVC: nothing beyond blogs, switches and strings; the phases' order is unknown.
