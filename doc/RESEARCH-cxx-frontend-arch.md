# A C++ front end architecture for the four structural costs

Status: proposal, 2026-12-10.  Nothing here is built.  The question: can the
C++ front end (`src/frontend/cplusplus/`) get to 5x clang, and what has to
change for it.

## The four costs

1. **Everything is built twice.**  The parser builds a syntax tree of the
   whole unit, analysis then walks it and builds a semantic tree.  Both, and
   every token, live to the end.
2. **Names are tracked twice.**  The parser has `DeclaredNames` (is this a
   type, a template, a namespace?), analysis has its own lookup.
3. **A template is analysed from syntax again** for every instantiation.
4. **Analysis is one object with shared state.**  `SemanticAnalysis` has
   about 490 member functions and 190 data members (a rough count of its
   declaration in `sema.h`), among them the position of the walk
   (`current_scope`, `current_declaration`).

## What they cost today

`vpp -fsyntax-only` on `unity/cplusplus.cpp` (222k lines preprocessed), main
of 2026-12-10, x86-64:

| | |
|---|---|
| time (clang: 2.77 s) | 0.93 s |
| peak memory (clang: 265 MB) | 357 MB; 307 MB with PR 1254 |
| semantic nodes, 48 bytes each | 79 MB |
| tokens, 20 bytes each | 36 MB |
| syntax tree | 30 MB |
| parser scopes and bindings | 23 MB |

Shares of CPU cycles (`perf`, inclusive, so they overlap):

| | |
|---|---|
| inside function bodies, analysis | 35.5% |
| inside function bodies, parsing | 21.3% |
| instantiation | 11.8% |
| the parser's name table (`DeclaredNames`) | 6.0% |

Headers, as a share of syntax-only cycles (the file against its `#include`
lines alone, about ±10%): Stockfish's 23 files 94%, the unity file 23%.

Two conclusions.

- **There are two goals.**  An ordinary file is nearly all headers: only not
  analysing them again helps much.  A unity file is nearly all its own code:
  only less work per line or more cores help.
- **Costs 1 and 2 are small.**  Removing the second name table is worth at
  most 6% here, and the syntax tree 30 MB.  They are not the reason to change
  the architecture.  Cost 4 is, and cost 3 follows from it.

## What others do

From general knowledge of these compilers; none of it was checked for this
document.

- **clang**: the parser calls Sema as it goes, so there is no syntax tree and
  one name table.  A template becomes a dependent AST, and instantiation
  transforms that tree; tokens are dropped, except cached member function
  bodies until their class is complete.  One thread per unit, and Sema's
  state is global.
- **EDG, MSVC**: MSVC long kept template bodies as tokens and parsed them at
  instantiation, and moved to trees because that is not conforming
  (two-phase lookup).
- **Zig**: files are parsed to a compact IR in parallel; semantic analysis is
  per declaration and on demand.
- **Carbon**: flat typed tables instead of a pointer AST; a generic is
  checked once and each specialization re-evaluates only its dependent
  values.  Its language was designed for this; C++ was not.

## Proposed design

**A unit is a table of declarations, built in order, and bodies, analysed
against it.**

1. **A declaration database**: entities, types, scopes, specializations.
   Append only, each record stamped with its declaration's sequence number.
   A lookup from a body sees records up to the body's own number (a class's
   members: up to the class's end, [class.mem]'s complete-class context).
2. **A body context**: everything about the walk (current scope, claims,
   pending conversions, diagnostics, its semantic nodes) in an object per
   body, not in `SemanticAnalysis`.  This is cost 4.
3. **One front-end pass per body**: the parser calls analysis, which answers
   its name questions, and builds the semantic tree directly (costs 1 and 2).
   Tentative parses must stay free of semantic effects: the parser asks, and
   commits only a decided construct.
4. **Templates once**: a definition is analysed into a dependent semantic
   tree, with the non-dependent names bound at the definition
   ([temp.res]); instantiation substitutes into that tree (cost 3).
5. **Phases**: declarations in order on one thread, skipping bodies by brace
   matching; then bodies on the pool.  Instantiations are requested into a
   shared table, and a specialization is claimed by one thread.

## What stops bodies from being independent

Each needs a rule before step 5 works:

- a deduced return type ([dcl.spec.auto]): callers need the body;
- constexpr and consteval functions: later constant evaluation runs them,
  so they are analysed on demand;
- class template instantiation and implicit special members: they add
  declarations from inside a body (the shared table, one claimant);
- access checks, ODR use, "needed" marks: collected per body, merged in
  order;
- diagnostics, mangling's local numbering and emission order: must not
  depend on the schedule.

## What it can give

If body parsing and body analysis (about 57% of syntax-only cycles on the
unity file) ran on eight cores and nothing else changed, the front end would
be about 2x faster; the limit with any number of cores is 2.3x.  The unity
file needs 1.7x for 5x clang.  That is a bound from a profile, not a promise:
the dependencies above serialize part of it.

For header-heavy files this design does little by itself.  They need the
database to be saved and mapped (`doc/PLAN-cxx-snapshot.md`'s prefix, today's
`-fcxx-prefix=`), which an append-only database with indices instead of
pointers makes cheaper.  What the prefix saves today was not measured here.

## Cost

Analysis is about 130k lines and the parser 15k.  Items 3 and 4 touch nearly
all of both.  The parser could no longer be tested alone, and
`bench/cxx-layering.py` forbids what item 3 does, so it would change too.

## Order of work

Each step is useful alone, and each can be the last.

| step | what | proof |
|---|---|---|
| A0 | measure: how many bodies on the unity file and Stockfish depend on another body (the list above), counted in the current front end | decides A3 |
| A1 | move the walk's state out of `SemanticAnalysis` into a body context | identical objects |
| A2 | sequence numbers on declarations; lookup takes a horizon (`horizon_hidden` already exists for part of this) | identical objects |
| A3 | analyse non-template, non-constexpr bodies after all declarations, still on one thread, in a shuffled order | identical objects and diagnostics at any order |
| A4 | the same bodies on the pool | speed; TSan |
| A5 | dependent trees for templates | instantiation share falls |
| A6 | parser and analysis in one pass | memory and name-table share fall |

A1 to A3 are the experiment: if a shuffled order cannot be made to produce
the same output, parallel analysis is off and the rest is not worth it.

## A0: how bodies depend on each other

2026-12-10, temporary instrumentation (not in the tree): each outermost
function body of `-fsyntax-only`, timed with the cycle counter, flagged when
during it a constexpr function was evaluated, a class specialization added,
a function or member instantiated, an implicit member declared, or its own
return type deduced.  The unity file was analysed preprocessed, with one
builtin refused in one function; Stockfish is its 23 files.  Percentages are
of all analysis time.

| | unity file: share of bodies | of analysis | Stockfish: share of bodies | of analysis |
|---|---|---|---|---|
| all bodies | | 72% | | 41% |
| instantiated from templates | 37% | 8% | 72% | 27% |
| written, nothing flagged | 54% | 19% | 23% | 2% |
| written, only adds declarations | 2% | 6% | 3% | 8% |
| written, evaluates constexpr or deduces its type | 8% | 38% | 2% | 3% |

The largest single body is 18% of body time on the unity file's run and the
ten largest 25% (Stockfish's first file: 6% and 33%).

What this says:

- Few bodies have a dependency (8% on the unity file), but they are the big
  ones.  A flag covers the whole body, so the 38% is what is *touched* by a
  dependency, not time that must run serially: a constexpr callee analysed on
  demand, once, is one wait.
- Own deduced return types are rare (0.1% and 0.4% of bodies).
- Instantiation inside written bodies (about 29% of analysis on the unity
  file) makes the shared specialization table the thing to get right: it is
  not a corner case.
- One body of 18% caps the speedup of body analysis at about 5x, which is
  above what the target needs.

Not measured: calls of functions with a deduced return type (the caller's
side), which bodies are template definitions, and how long a body would
actually wait.  So A0 does not rule the design out and does not show that it
pays; A3 (shuffled order) is still the test.

## One thread first: parse and analyse together

Decided 2026-12-11: single-thread speed comes first.  The parallel steps
(A1 onward) wait.

### What was measured

On `unity/cplusplus.cpp` and `unity/codegen.cpp`:

| | cplusplus | codegen |
|---|---|---|
| syntax tree nodes | 976k | 517k |
| of them in ordinary function bodies | 54% | 39% |
| in member bodies written in their class | 3% | under 1% |
| in template function bodies | 6% | 17% |

`constexpr` functions were not told apart, so the first two rows are upper
limits for what can be dropped.  Nearly all discarded nodes came from reading
each class twice; PR 1257 reads it once (-2.4% and -2.5% of `-fsyntax-only`
instructions, memory unchanged).

### Where the code stands

- The whole unit is parsed, then analysed (`driver/compile.cpp`,
  `analyse_translation_unit`).  The prefix path already does it in two
  parts: `Parser::prefix_declarations` hands over declarations and
  `SemanticAnalysis::analyse_declarations` takes a list.
- The parser asks its own name table, not analysis.  About 50 call sites
  look a name up, about 30 declare one.
- Template definitions are not analysed by default
  (`analyse_all_templates`): analysis cannot answer the parser's questions
  inside a template.
- Analysis keeps references into the tree (template definitions, default
  arguments and more); `lower/` reads entities' definitions as semantic
  nodes.  Which syntax references outlive their declaration is not mapped.

### Steps

Each step is measured and kept only if it pays; each must leave syntax
dumps, diagnostics and objects as they are.

- **B0. One declaration at a time.**  Parse a top-level declaration, analyse
  it, go on.  A namespace and a linkage-specification are walked into, or a
  file in one namespace is one declaration.  Nothing is freed yet.  Expected
  gain: cache locality only, unmeasured.  The risk is analysis that reads
  what is parsed later; diagnostic order also changes where a file has both
  syntax and semantic errors.
- **B1. Map what is retained.**  A build that poisons a body's nodes after
  its analysis (ASan, or a scramble kind that is no real kind) finds every
  late reader: constant evaluation, templates, deduced return types, local
  classes and lambdas, diagnostics, dumps, `vref`.  An earlier trial of this
  was flawed (its scramble value was a legitimate kind), so its results say
  nothing.
- **B2. Drop ordinary bodies.**  After analysing a body that is none of the
  retained cases, truncate the tree to where the body began.  A body is at
  the end of the node array only if it is analysed right after it is parsed,
  so member bodies deferred to their class's end are parsed there too, one
  at a time.  Gate: tree memory down by a third or more on both files.
- **B3. Tokens.**  The same for a dropped body's tokens, if their readers
  (locations in diagnostics and debug info) can keep a smaller record.
- **B4. One name table.**  The parser asks analysis.  Needs every template
  definition analysed when it is read, and declarations visible to analysis
  as the parser passes them.  This is the large step and it is worth at most
  about 6%; decide after B2.

### What it will not do

B0 to B3 save memory and some cache misses; they remove no analysis.  The
estimate for everything including B4 is around 11%, nowhere near 5x.  For
ordinary files the lever stays reuse of analysed headers.

## Not recommended now

- Per-kind node sizes: 25 MB, 2500 accesses to change.
- Dropping syntax and tokens in the current design: at most about 50 MB on
  the unity file.  A first experiment did not get far enough to say who still
  reads finished syntax.
- A new lexer: lexing is 5.5%.
