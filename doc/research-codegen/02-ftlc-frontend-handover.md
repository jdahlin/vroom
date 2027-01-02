# FTLC's front end and its hand-over to code generation, against vroom's

1. At the hand-over the two IRs are the **same size** for plain code (5 small files: FTLC 367 instructions, v++ 417 with slots at `-O0`; without the `std::vector` file 326 and 325). FTLC too gives every local an alloca and needs mem2reg.
2. The difference is **which functions exist**: `v[i]`, `size()`, range-for over `std::vector` are expanded in FTLC's sema; v++ hands over 8 functions where FTLC hands over 1.
3. FTLC lowers only what `main` reaches, over the whole program. index-cpp `-O0`: 9,368 functions against 40,534 (RECORDED).
4. The hand-over itself (building VIR) is about 10 % of what v++ does behind its analysis at `-O2`; passes and inlining are about 65 %. Lowering is still 8x to 28x FTLC's in time (RECORDED).
5. The plan's list "what is worked out again" is mostly TRUE as facts about code, but each row I could cost is small: escape 1.2 %, loop structure 0.4 %, library names 0.9 %, noreturn 0.1 % of the back end (MEASURED). Only rotation (3.6 %) and promotion (3.5 %) are visible. It argues for better code, not for much speed.
6. Two rows lose *code quality* today: inlining into an `invoke` turns `noexcept` calls into invokes, and non-null and alias facts that clang uses are missing (MEASURED).
7. `FunctionBuilder` is the one entrance for C, C++ and Rust on main. Its interface does not force slots on scalars, but it has no operation for a variable or a block parameter, so every front end uses slots.
8. FTLC joins by **one token stream and undo lists**, not by linking. It never falls back to separate units: it refuses. I made it accept one invalid program and reject one that g++ builds.
9. FTLC's `-c` stores source; its object-per-file mode has none of the joined gain: 8 files of the same headers cost 185 M with `-c`, 27 M joined (MEASURED).
10. For v++ on Stockfish the joined unit saves 8.8 → 7.7 G behind the front end at `-O2` (1.14x), 2.8 → 1.9 G at `-O0` (1.5x), but 15.8 → 1.9 G in the front end (RECORDED). The repeated work is the front end's; the back end's gap is cost for the same work.

R = `the research checkout`, main 92bcfbc932. F = `R/build/research/ftlc-src` (0.6.2). The FTLC binary is 0.5.10.
`v++` is branch optimizer-2g-efa990's (rebuilt 2027-01-02 10:41, ahead of main in compile speed, without #2365).
MEASURED = by me on 2027-01-02, inputs in `R/build/research/tmp/02/`. RECORDED = from a document. INFERRED = from reading code.

## 1. What the front ends hand over

| | FTLC | vroom C++ |
|---|---|---|
| Tree | typed AST built by the parser; sema is the same pass. `Expr` 64 bytes, `Stmt` 48, `Var` 96, `Func` 264 (F/src/front/ast.h:621, 673, 509, 788) | syntax tree, then sema's model, then VIR |
| C++ left in it | none: about 41 expression kinds; constructors, conversions, `new` are Call, Assign, Cast | all: `sema/lower/` lowers each construct |
| Read by | F/src/ir/lower.cpp, 3,835 lines | `sema/lower`, `codegen/gen` and `codegen/vir`, 48,926 lines together (`wc -l`; includes builtins, two ABIs, coroutines, debug data) |
| Templates | the tokens are parsed again with bindings (F/src/front/sema_templates.cpp:11836) | dependent tree substituted |
| Library bodies | not lexed until used (F/src/front/lexer_raw.cpp:611) | parsed and analysed |
| Exceptions | a flag tested after each call that may throw; cleanup repeated at each call site. No tests at all if the program has no `throw` or `try` | invoke and landing pads; an unwind node is written once however many calls use it |
| IR form | SSA with allocas; values of 32 or 64 bits as they are | VIR with slots; integers widened to 64 bits at each parameter, argument and result (`to_piece`, `from_piece`, function-builder.cpp:722, 737) |
| Loops | test copied in front at once (`loop`, F/src/ir/lower.cpp:1804) | test on top (`loop`, sema/lower/statements.cpp:432) |
| `&&`, `\|\|`, `?:` as values | branches, no stored bool in conditions | a slot each (lowering.cpp:3792, 3914); conditions branch directly |

INFERRED from the code, except sizes, which are `static_assert`s.

### Demand
- FTLC: `Parser::use` queues a body when something names it (F/src/front/sema_overload.cpp, about :135). `drain_lazy` (sema_templates.cpp:11905) runs until empty.
  Lowering starts from `main` and the roots (F/src/ir/lower.cpp:438) and makes a function at its first reference (`func_of`, :857). Nothing unreached is lowered.
  Non-template free functions of the user's source are parsed at once.
- vroom: the whole unit is analysed first. Lowering then walks work lists (lowering.cpp:190-281) from what must be emitted.
  So vroom also lowers on demand; what differs is the root set (every external function of each unit) and the depth of the library.
- Bodies v++ analysed and never lowered: 7,215 of 46,661, 54 of 582 ms (RECORDED, prior/EXPERIMENT-fast-sema.md). Laziness alone is worth about 9 % there, not the gap.

### The library image
F/src/front/libimage.cpp holds **tokens, macro tables and demand records**, no types, AST or IR. It gives the back end nothing directly.
It is worth 0.17 of 3.05 G on Stockfish (RECORDED, prior/RESEARCH-stockfish-avx2.md 5). What helps the back end is that the library is FTLC's own and shallow.

### Order, threads, memory
Parse on one thread to the end; free the tokens; `IR::lower` (threads; F/src/driver/main.cpp:4019); `release_ast` (:4064); `IR::optimize`, which also generates code (:4124).
There is **no overlap of front end and codegen in FTLC**. vroom's prototype with lowering on threads went from 310 to 66 ms on six (RECORDED, prior/PLAN-parallel-pipeline.md).

### What FTLC's sema decides that its optimizer then has
`std::vector` and `std::string` are flags on the type; indexing and observers are expanded in the tree (F/src/front/sema_owning.cpp:49, 92).
Lowering adds alias classes per scalar, one for container headers; reference sizes; restrict; nsw; array extents; cold and noreturn attributes; returns by pieces.
`finish_exceptions` (sema_exceptions.cpp:541) spreads "may throw" over the whole call graph.
Counter-evidence: FTLC is not free of name compares. lower.cpp has 25 `== "__builtin…"` (grep).

## 2. Five functions through both (MEASURED)

`v++ -O{0,2} -std=c++20 -fvir-dump-after=all -S` and `ftlc -std=gnu++20 -O{0,3} -S --emit-ir`. User functions only.
v++'s first count is after its first canon; at `-O2` callers already contain reduced callees. Slots are not instructions in VIR, allocas are in FTLC: v++'s `+n` is its slots.
FTLC's dump is after `optimize`, which at `-O0` does little.

| File | v++ `-O0` handed over → left | FTLC `-O0` | v++ `-O2` handed over → left | FTLC `-O3` left |
|---|---|---|---|---|
| getter (3 functions) | 24+3 → 20 | 22 | 25+1 → 14 | 13 |
| destructors, try, throw (5) | 156+17 → 110 | 187 | 177+15 → 91 | 215 (abort and throw inlined) |
| class by value (3) | 57+9 → 52 | 68 | 90+8 → 56 | 60 |
| switch (1) | 56+3 → 39 | 49 | 56+3 → 26 | 30 |
| loop over `std::vector` | 72+20 → 66, in 3 functions | **41, in 1** | 89+11 → 52, in 8 functions | 77 (vectorized) |
| Sum | 365+52 → 287 | 367 | 437+38 → 239 | 395 |

- v++ runs 1,340 passes over these at `-O2`; 46 (3.4 %) change the body; 27,133 instructions are visited for 437 handed over. So the cost is the number of passes, not the size of what they get.
- v++ ends **smaller** than FTLC in four of five. FTLC's IR is not cleaner at the end.

Work v++ makes and then removes, at `-O2` (437 → 239, 45 % gone):

| Made by the lowering | Seen | Who removes it |
|---|---|---|
| slots for parameters, locals, `&&`, `?:` | 38 → 0 | slot-forwarding, slot-promotion |
| `trunc`/`ext` pairs at pieces | `op`: 16 trunc, 7 ext; `work`: 16, 15 | simplify |
| bool widened to i64 and back around an inlined call | `total`: `ext.4u`, `trunc`, `ext.1u`, `ext.1u`, `icmp.eq 0`, `brif` for one compare | simplify |
| one-instruction blocks around inlined calls | `total`: 8 blocks for a 3-block loop | join-blocks |
| iterator helpers as functions | 7 for `total` | inlining |

Cleanup blocks are **not** in this list: `work` has 3 landing pads and repeats nothing, where FTLC writes `~Guard` 5 times on exception paths.

## 3. How much is the hand-over, how much the back end

| Number | Value | Source |
|---|---|---|
| Stockfish `-O2`, behind the analysis | lowering 0.66 of 6.02 G (11 %); passes and inlining 3.91 (65 %); machine code 0.99 | RECORDED, proposed plan |
| The same, my run | lowering 2.0 % and back end 18.3 % of all: lowering is 10 % | MEASURED, `perf record` of `v++-fp`, 37,824 samples |
| index-cpp, lowering | 0.31 s against 0.04 s | RECORDED, EXPERIMENT-fast-sema |
| FTLC's own source `-O0`, lowering | 1.7 s against 0.06 s (28x); codegen 2.6 against 1.3 | RECORDED, RESEARCH-ftlc-gap |
| index-cpp `-O0`, functions emitted | 40,534 against 9,368 (4.3x); 578,000 against 308,000 instructions each (1.9x) | RECORDED |
| index-cpp `-O0`, minimal library, behind the front end | 3.2 against 0.6 G cycles | RECORDED, PLAN-compile-speed |

Conclusion. The *amount* of IR per function is equal. What sema contributes is the number of functions: 4.3x with libstdc++.
A library as shallow as FTLC's still leaves 5x behind the front end at `-O0`, so the library does not explain the rest.
The direct cost of lowering is 10 %; removing all of it does not reach FTLC.

My Stockfish totals (56.9 G syntax-only, 62.0 `-O0`, 66.5 `-O2`) are far above the plan's 14.04 G base, with the same flags file: the headers that the binary found differ, I did not find out how. Only shares are used from that run.

## 4. Claims of the proposed plan

Shares are inclusive, of v++'s back end on Stockfish `-O2` (18.3 % of the run = 100 %). MEASURED with `tmp/02/sf/incl.py`. Lines are main's.

| Claim | Verdict | Evidence | Does the front end know it then? | Cost of finding it again |
|---|---|---|---|---|
| Address taken: C records it, sema does not; 16 places call `slots_escaping` | CONFIRMED (17 calls in 16 files) | C: c/expression.cpp:698; of locals read only in c/lower/calls.cpp:618. sema records it for labels alone. `slots_escaping` alias.cpp:80 reads the whole function | sema: at the end of the body, if it noted it. But the answer **improves** after inlining (a reference passed to an inlined callee), so a front-end bit is only the first answer | 1.2 % |
| `promote` has 5 rows and 2,500 lines | NOT CHECKED | | | slot-promotion 3.5 %, slot-forwarding 0.7 % |
| Loops: labels and branches; found again in 13 files; `rotate-loops` moves the test | PARTLY | sema/lower/statements.cpp:432 and c/lower/statements.cpp:287, 335 put the test on top; `branch_back` does say "may be taken to end". I found 7 callers of two finders (`loops_build`: 5; private `loops_find`: 2), besides private back-edge scans; 27 files in `vir/pass` name a latch or back edge (grep, unsorted) | yes, for written loops; not for `goto`, and unrolling, inlining and threading change them | `loops_build` 0.4 %; rotate-loops 3.6 % |
| Nothrow known only as `call` instead of `invoke`; inlined into an `invoke`, calls become invokes again | CONFIRMED | `may_unwind`, inline.cpp:475, excuses only pure and const calls. Test `g`: `nt() noexcept` called twice in an inline function becomes two `invoke`s with a landing pad | yes: `non_throwing`, lowering.cpp:2886, asked at each call and dropped. C++ never sets `AstSymbolFlagNothrow` | not time but code: needless invokes, blocks and table entries. Number in Stockfish not counted |
| `[[noreturn]]` gets a trap, and is found from bodies | CONFIRMED | `b.trap()` in `Lowering::call`; `noreturn_calls_mark` (build-attempt.cpp:818) tests a symbol flag that only C sets; `virbuild_never_returns` :362 reads bodies | yes, `is_noreturn()` | 0.1 % |
| Only reference parameters are marked non-null | CONFIRMED | lowering.cpp:1189 alone. `this == nullptr` and `&r() == nullptr` are compared at run time; clang 23 folds both to 0. C's `nonnull` and `returns_nonnull` not looked at | yes | code only |
| One alias tag for pointers, none for classes | CONFIRMED | `alias_tag`, sema/lower/aliasing.cpp:60; `AliasTag`, gen.h:73. Tests `tags` (A::x, B::y) and `members2` (Q::x, Q::y): v++ reloads, clang does not; int against float works | yes: `is_in_union` already walks the member expression | code only |
| Library functions by name, in three places | PARTLY: more places | library-calls.h:25, math-calls.cpp:237, const-calls.cpp:346, memory-calls.cpp:313, simplify.cpp:176; x86 mnemonics by `strcmp` in arch/x64/vir/instructions.cpp:2011-2111 and moves.cpp:185-215 | yes: sema has `library_builtin()` (lowering.cpp, `call`) | 0.9 %; `virbuild_optimized_cost`, 0.7 %, goes to `strcmp` of pass names (INFERRED from build-attempt.cpp:545, 572) |
| C++ writes its symbols into C's table with a dummy type | CONFIRMED, intended | `untold_function_type`, sema/lower/back-end.cpp:176: type `void()`, except `returns_int32` | yes, and VIR has the signature | none seen |
| `std::move` and its like are never calls | PARTLY | `library_identity`, rules/expression/library-identity.cpp: not when the argument is a prvalue, `forward<T&>` of an rvalue, or the signature is unusual. Test `mv`: no call | | |
| A cleanup is made only for a call that may throw | CONFIRMED | `before_call`, sema/lower/exceptions.cpp:224: no pad if it cannot throw or nothing is live | | |
| `FunctionBuilder` is the one entrance, 3,800 lines | CONFIRMED; 4,507 lines with gen.h | section 5 | | |

What can be costed in this table is about 10 % of the back end, 7 % of it rotation and promotion. Passes as a whole are 42 %, and `simplify` alone 10 %.
**The facts are worth handing over for the code they give. As a compile-speed argument the table is weak.**

Out of date elsewhere: doc/PLAN-codegen-architecture.md says branch hints do not reach VIR from C++. On main they do (statements.cpp:356, 400; `branch_if` sets the flags, function-builder.cpp:2033).

## 5. Is `FunctionBuilder` the one entrance, and is it fit?

One entrance: yes for all three. `cplusplus/c/lower/` (6,501 lines), `cplusplus/sema/lower/` and `rust/lower.cpp:1003, 1534` (and `evaluate.cpp:503`) construct it. A grep for `vir::emit<`, `slot_add`, `function_begin` outside `src/vir/` finds only `codegen/gen/`.
Others that make VIR, none of them for a front end: `vir/parse.cpp` (text), `PrebuiltFunctions::read` (link-time objects), `vir/inline.cpp`, `vir/coroutine.cpp`, and every pass through `vir/edit.h`.

What its interface decides (gen.h:553-1040):

| Property | Effect |
|---|---|
| `slot()` and `load`/`store` of a `Place` are the only ways to have a variable | every front end makes slots: 55 `slot(` in sema/lower, 12 in c/lower, 7 in rust (grep) |
| `Value` is SSA and may cross blocks; `this` is kept as a value above `-O0` | slots are **not forced** for what is assigned once |
| no block parameter in the interface; `join_returns` makes one inside (:2891) | `?:` and `&&` cannot be values without a slot |
| `to_piece`/`from_piece` are the caller's duty; calls take 64-bit pieces | the trunc/ext pairs of section 2 |
| `compare` gives an i32; `branch_if` tests an i32 | bool chains through inlined calls |
| target operations by name: `x86_*`, `wasm`, `x87`, `crc32c`, `hint`, `next_argument` per ABI | the low-level choices are in the front ends' hands |
| no call attribute but allocation and musttail; no nothrow, noreturn or nonnull result | three rows of section 4 cannot be said |

INFERRED: it can stay. What is missing is additive (a variable, call facts, a loop). What is wrong is pieces at every call.
Evidence against blaming slots: FTLC has the same allocas, and promotion is 3.5 % of the back end.

## 6. Many units as one: how FTLC does it

**The mechanism.** With several sources (or `-c` objects, which hold source text) the driver builds one text in which each file ends in a marker, `__ftl_tu_end`. One parser reads it all.
At a marker `end_translation_unit` (F/src/front/parser.cpp, about :1830-2040) undoes what was the file's own. `-c` with several files: one object of source each, nothing joined.

| Danger | FTLC's answer | Where | My test (binary 0.5.10) |
|---|---|---|---|
| Macros leaking | undone at a file's end; a shared header's are replayed from a log | RECORDED, RESEARCH-stockfish-avx2 5.4 | `M` of a.cpp not seen in b.cpp: right |
| Include guards | a header is reused only if the macros it depends on have the same values and the surroundings are the same; else read again | RECORDED, same | reused under `#define own renamed`: right |
| Headers a file did not include | each file has a set of headers read; lookup hides others (`view_hides`, `exact_reads`, parser.cpp:1735) | read | **wrong**: `z1.cpp` includes own.h, `z2.cpp` does not and calls `own()`: accepted. In the other order refused |
| ... of the library | | | `std::vector` without `<vector>` accepted after a file that has it; also accepted alone |
| `static`, unnamed namespaces | `tu_local_` entries leave the symbol table; each unnamed namespace is renamed `(tuN-anonymousK)` (parser.cpp:1944, 2032) | read | equal names with different types in two files: right |
| using-directives | `unit_usings_end` takes back those of the main file | read | not leaked: right |
| Overloads declared later | not checked where | | `pick(1)` differs per file as it should: right |
| Templates, instances | an instance equal to an earlier unit's is linked to it (`link_earlier_unit_instance`, :2471) | read | |
| ODR: classes that differ | compares tokens (`tu_first_difference`), warns `-Wodr`, keeps both | parse_decls.cpp:8260 | two `S`: warning, each file its own, prints `4 104`; g++ printed `4 1` |
| ... through one header under other macros | | | warning **and error** "redefinition of 'Cfg'". g++ links it (the program breaks the one-definition rule) |
| Two external definitions | error "multiple definition" | `tu_redefinition`, parse_decls.cpp:7725 | right |
| Flags per file | `-D`, include directories and language stay per file. Code flags do not: `-O` is the maximum, ISA the union, `-fwrapv`, `-fno-strict-aliasing` and the like of any file hold for all (driver/main.cpp:3531-3560) | read | `-O0 -c` file linked with an `-O3` one saw `__OPTIMIZE__`: **wrong** for that file |
| `-funsigned-char`, `-fgnu89-inline` that differ | refused | :3545-3551 | refused |
| C with C++ | C++ files are put first; language per file | :3522 | `int new` in C: right |
| Static initialization | order of the command | | right |
| Foreign objects | refused | | `g++ -c` object refused |

**Fall back:** I found none, neither in the code read nor in tests. What cannot be joined is an error for the program. Rules for v++ must be stricter: it has to take foreign objects and give what separate compiles give.

What it gives, eight files that include `<vector>`, `<string>`, `<map>`, `<algorithm>` (`perf stat -e instructions:u`, MEASURED):

| | one file | eight files | one file with all eight functions |
|---|---|---|---|
| ftlc joined, `-O0 -j1`, with link | 25.6 M | **26.8 M** | |
| ftlc `-c` | 25.1 M | 185 M | |
| v++ `-fsyntax-only` | 870 M | 6,654 M | 873 M |
| v++ `-O0 -c` | 926 M | 7,110 M | 936 M |
| v++ `-O2 -c` | 949 M | 7,268 M | 1,045 M |

The two factors for v++ (Stockfish, 23 files, vroom's intrinsics; RECORDED, RESEARCH-stockfish-avx2):

| | 23 units | One unit | Work repeated | FTLC, one unit | Cost for the same work |
|---|---|---|---|---|---|
| Front end | 15.81 G | 1.86 G | **8.5x** | 0.51 G | 3.6x |
| Behind it, `-O0` | 2.8 G | 1.86 G | 1.5x | 0.3 to 0.4 G | **about 5x** |
| Behind it, `-O2` | 8.8 G | 7.7 G | 1.14x | 2.0 to 2.2 G | **3.5 to 3.8x** |

Of 4,180 functions in Stockfish's `-O0` objects 2,442 have different names (same source). For Skia, keeping compiled functions between files was "measured and not built": 0.47 of 4.6 MB of code (doc/PLAN-header-sharing.md).

## 7. What vroom has that goes this way

| Part | State on main | Shares lowered bodies? |
|---|---|---|
| `v++ a.cpp b.cpp` | a `Session` runs the compiles on an `Executor`'s threads in one process (src/vroom/executor.cpp); file text and start-up shared; on the optimizer branch also analysed `<immintrin.h>` (`vroom/analysed-intrinsics.h`) | no |
| `vbuild` | compiles in its own process or forked servers; prototype to daily use (doc/STATUS.md:42) | no |
| Header sharing (doc/PLAN-header-sharing.md) | built, opt-in. Headers analysed once, a **fork** per file. Skia 1,199 → 441 G, Stockfish 85.5 → 59.9 G. Its miss rules are a tested list of what must hold, stricter than FTLC's. "No table is shared between threads" | no: children share nothing after the fork |
| Link-time optimization (doc/PLAN-lto.md) | L1-L6 done on ELF. VIR of several units in one link, functions taken across units with references renumbered (`references_renumber`, codegen/link-exports.cpp:52) | small external functions only. **Inline functions and instances are excluded**: `is_offered` refuses Weak and Linkonce (:226) |
| Parallel pipeline (prior/PLAN-parallel-pipeline.md) | prototype: lowering threads share one registry of symbols | within one unit; its step 3 is "not correct on larger programs" |

The plans conflict with the decision: PLAN-lto "Not chosen: one unit of the whole program", and PLAN-header-sharing rule 3, "one mechanism: a fork".

### State per unit that stands in the way of sharing one lowered body

| State | Where | Kind of obstacle |
|---|---|---|
| Symbols are the unit's numbers, in `symaddr`, `tlsaddr` and landing-pad clauses | `cc::Unit::syms`; `Lowering::symbols` by declaration index (lowering.h:1057) | solved for LTO by renumbering |
| String numbers, label numbers, `asm` numbers | `cc::Unit::strs`, `labels` | strings solved; functions with labels or `asm` refused |
| Names of kept constants, temporaries, guards, closures | `merged_constants`, `static_temporary_name`, `thread_guards` (lowering.h:658, 1335, 1011); `unit_number` of closures | numbered in order of meeting: the name depends on the unit |
| Work lists filled as a body is lowered | `inline_used`, `implicit_members`, `destructor_bodies`, `thunks`, `dynamic_initializers` | a shared body must bring the list of what it needs |
| What was lowered before changes the result | constants folded or not; `block_bytes` (RECORDED, PLAN-parallel-pipeline) | a correctness bug for sharing, to be fixed first |
| Locations | `FunctionBuilder::location` takes the front end's numbers | dropped by LTO's copies; `-g` needs them |
| Debug events | `NamedBlocks::debug_events` has the unit's symbols | as above |
| Options fixed while building | the constructor's `windows`, `wraps`, `signals`; `types_alias_apart`; `finite_loops`; vector registers of the function | part of the key of a shared body |
| Target features | read from the unit's symbol (`x86_features_get`, build-attempt.cpp:308) | part of the key |
| Cost, purity, "returns twice" | `PrebuiltFunctions` by symbol number, one store a unit | moves with the body |
| The analysis itself | bodies exist only after each unit's `Context` has made them: types, declarations and instances are its own | **the main one**: without one `Context` a shared body saves lowering and passes (factor 1.14 to 1.5), not analysis (8.5) |

VIR itself holds no pointer into sema, so a body can move; LTO proves it.

## What this implies

1. Aim the rewrite at the number of pass runs and the cost per instruction, not at a smaller hand-over: equal sizes (section 2), 65 % in passes (section 3).
2. Hand over nothrow, noreturn, non-null and member tags for better code; do not count on them for speed (section 4).
3. `FunctionBuilder` can stay, with variables and call facts added (section 5).
4. Loops could be built rotated by both lowerings; `rotate-loops` is 3.6 % and would still be needed for loops from inlining and `goto`.
5. Joining units belongs to the front end first: 8.5x repeated there, 1.14x to 1.5x behind it (section 6).
6. Sharing lowered bodies can start from LTO's renumbering; its exclusion of inline functions is the piece to change (section 7).
7. FTLC's joining is not a model of correctness. The miss rules of header sharing are the better specification, with separate compiles as the fall back that FTLC lacks.
8. Lowering must not depend on what was lowered before, whichever design is chosen (section 7).

## Gaps and doubts

- Costs of section 4 are for one program and one option set, from the frame-pointer build of 00:54, not main. Rows with "code only" have no number for how much faster programs get.
- The counts of section 2 are for five tiny files. FTLC's `-O0` counts are after its `-O0` pipeline, which may have removed something.
- v++ found heavier headers in my runs than in the prior ones; the eight-file ratios hold, the absolute numbers are not comparable with Stockfish's.
- FTLC's tests are on 0.5.10, its code read is 0.6.2: the leak of `own()` may be fixed. I did not read include_expand.cpp fully; macro replay is from the earlier document and my two tests.
- Not traced: how FTLC treats modules or PCH in joined units, `-g` over units, LTO object cost when used as the sharing mechanism.
- I did not count invokes made from `noexcept` calls in a real program.
- The proposed plan's "13 files" for loops and "5 private structs" were not recounted fully.
