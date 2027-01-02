# Plan: a new code generator behind the two ends that stay

**Status: proposed 2027-01-02, nothing decided.**  The owner asked for it: a code generator that is typed, has one
of each mechanism, does not work out again what the front end knew, makes better code at `-O2` and `-O3`, and comes
near the compile time of FTLC where that is possible.

The proposal in short: replace the representation, the passes' order and the machine layer, one half at a time,
between two interfaces that stay.  Those are `codegen/gen/FunctionBuilder` above and the object writers below.
It is a rewrite, but never a day on which nothing works.

## What it costs today

User instructions of `v++` for Stockfish's 23 files (AVX2), with those of `-fsyntax-only` (14.04 G) taken off,
measured on `claude/optimizer-2g-efa990`, before C's walker went from main (#2365):

| | `-O0` | `-O1` | `-O2` | `-O3` | FTLC |
|---|---:|---:|---:|---:|---:|
| Back end, G | 2.30 | 5.82 | 6.02 | 6.28 | 2.03 |
| Runs of a pass, thousands | 29 | 120 | 127 | 127 | |
| VIR instructions those runs looked at, M | 1.1 | 15.1 | 16.4 | 17.0 | |
| VIR instructions lowered, thousands | 152 | 117 | 120 | 125 | |
| `Editor::finish`, thousands | 2.3 | 14.1 | 14.1 | 14.2 | |

FTLC's is 1.63 G of optimizing and 0.40 G of code generation.  It does not make the same code, so it
says what is possible, not what is enough.

Where the 6.02 G of `-O2` go, from a profile (1 sample is 1 M instructions, so they do not add up exactly):

| Stage | G | For each VIR instruction that is lowered |
|---|---:|---:|
| The front end's lowering, which builds VIR | 0.66 | 5,500 |
| Passes before inlining | 0.88 | 7,300 |
| Inlining | 0.55 | 4,600 |
| Passes after it | 2.48 | 20,700 |
| Lowering to the machine, with 0.31 of register allocation | 0.72 | 6,000 |
| Writing the object, with 0.16 of assembling text | 0.27 | 2,200 |

Four things follow.

1. **Passes are 56 %, and it is the number of visits that costs.**  An instruction that is lowered was looked at 136
   times, for about 200 instructions a visit.  No single visit is slow: a dozen changes in a week of profiling took
   the back end from 8.5 to 6.0 G, each worth 0.3 to 3 %, and the profile is flat now.
2. **At most one run in nine ends in a structural edit** (14,135 of `finish` in 127,462 runs).  The others walk the
   function to find that there is nothing to do.
3. **The levels hardly differ.**  `-O1` runs 94 % of the passes of `-O2`, and `-O3` costs 4 % more than `-O2`.  There
   is no fast level between `-O0` and `-O2`, and no level that spends time for better code.
4. **Even without passes it is too much**: `-O0` costs 2.30 G, more than all of FTLC with its optimizer.

Editing in place, in today's representation, was looked at as a step of its own: it could save at most 0.37 G, as
passes rely on values being numbered in order.  The representation has to change together with what runs on it.

## What is worked out again

Read in the sources, not measured one by one:

| The front end knows, or could record | The back end |
|---|---|
| Whether a local's address is taken (C records it; sema does not, and would have to) | every local is a slot; `promote` has 5 rows and 2,500 lines; 16 places call `slots_escaping`, which reads the whole function each time |
| A loop's test, body, step and exit | gets labels and branches; finds loops again in 13 files, and `rotate-loops` moves the test that the lowering put on top |
| That a callee does not throw | learns it only from `call` in place of `invoke`; inlined into an `invoke`, its calls are made `invoke` again |
| `[[noreturn]]` | gets a trap behind the call, and finds the property from bodies |
| That `this` and a returned reference are not null | only parameters that are references are marked |
| Which member an access is of | one alias tag for all pointers, none for classes |
| Which library function a name is | compares names, in three places |
| The type of a symbol | C++ writes its symbols into C's symbol table, with a dummy type |

Sema already does two things well, and they stay: `std::move` and its like are never calls, and an exception's
cleanup is made only for a call that may throw.

Inside the back end, 7 files (2,400 lines) ask whether a load sees a store, at least 4 find a loop's trip count, and there are 5
private structs for an access.  `vir::Insn` is `uint32_t a, b, c`, each "a value, an immediate, a table index or an
extra offset"; about 12,000 lines name `uint32_t`.

## The design

### What stays

- **`FunctionBuilder`.**  Since #2365, C, C++ and Rust all come through it: one entrance of 3,800 lines.
- **VIR as a language**: its operations, types, text form, meaning and interpreter ([SPEC-vir.md](SPEC-vir.md)).  So the tests
  in `src/test/vir*/`, the binary form and link-time optimization keep their meaning, and the old and new
  halves can be translated to each other.
- **The object writers, unwind tables and debug sections**, and every run suite.

### One representation, typed

- A value, a block, a slot, a symbol and a constant each have an index type of their own.  Nothing converts
  between them, and arrays are indexed by them (as `ClassIndex` in sema).
- An instruction is read and made through a view of its operation (`view.as<Load>().address`), made from the table of
  operations.  `a`, `b` and `c` are private to it.
- **A value keeps its number for as long as it lives.**  A block has an ordered list of its instructions.  An edit
  touches what it changes; numbering in order happens once, in front of lowering.
- A value knows its uses, so that a change puts exactly its readers on a list of work.  This costs memory and time at
  each edit, which is the largest uncertainty of the design, and the trial measures it.
- Constants are values outside the blocks and are never moved.

### Facts are recorded once

The builder takes what the left column above says: attributes on a call, a local without an address, the blocks of a
loop, the member of an access, the number of a library function.

- A local whose address nobody takes becomes a value directly from `-O1` on.  At `-O0` it stays in its slot for
  the debugger.
- Dominators, loops with their trip counts, escaping slots, uses and block frequencies each have one owner, which
  caches them.  An edit says what it invalidates.  (A cache of loops was not worth it alone: finding them is 0.7 % of SQLite's `-O2`.
  Here the point is that there is one of each.)

### Passes run when there is something for them

1. **One simplifier with a list of work** does folding, value numbering, known branches, unused values and forwarding
   from stores.  It takes the place of the 17 rows of `simplify` and the passes around them, and visits what changed.
2. **One analysis of memory** answers which store a load sees, for forwarding, dead stores and moving out of loops.
3. Other passes state what they need (a loop, a call, a slot, a vector) and do not run on a function that has none, nor
   on one that has not changed since they last found nothing.
4. A function is simplified before it is inlined, as now.  After inlining, only what came in is on the list.

### Levels that mean something

| Level | What it is for | Proposed limit, back end, G |
|---|---|---:|
| `-O0` | the fastest compile; no pass | 1.0 |
| `-O1` | one round: simplify, inline, loops' invariants, a fast allocator | 2.0 |
| `-O2` | good code: memory, loops, vectors, an allocator that weighs the whole function | 4.0 |
| `-O3` | the best code, which may cost time | no limit; each pass shows what it gains |

The limits are targets and not estimates.  Parity with FTLC is meant for `-O0` and `-O1`.  At `-O2` and above, code
at least as fast as clang's comes first.

### One machine representation

Instruction selection makes records of the target's own table: the operation, and each operand with its class, width and
whether it is read or written.  The allocator, the clean-ups, the encoder and `-S` read that table.  Text is
made only for `-S` and read only for inline assembly.  Most open rows of "What the entries ask for" in
[CODEGEN-miscompiles.md](CODEGEN-miscompiles.md) ask for this.

For better code, in the order that the counts on V8 point to ([PLAN-codegen-architecture.md](PLAN-codegen-architecture.md), CA3):
an allocator that splits a value's life by block frequency (frame accesses are 1.95 times clang's), then
scheduling for `-O3`.

## The steps

Two translations, old VIR to new and new to old, let either half run with the other.  They are deleted at the end.

| Step | What | Done when |
|---|---|---|
| N0 | This branch's changes land, rebased on main; the table above is measured again | the numbers are main's |
| N1 | Facts through `FunctionBuilder`, used by today's passes | each fact deletes the code that found it |
| N2 | The typed representation, the two translations, the verifier and the text form | every VIR test goes through both translations unchanged |
| N3 | **The trial**: the simplifier with its list of work, locals as values, analysis of memory, and the inliner, at `-O1` on x86-64 | see below |
| N4 | The machine layer for x86-64, at `-O0` first | `-O0` within its limit, all run suites |
| N5 | The passes of `-O2` move over, or are replaced; each old one is deleted with its successor | the speed programs and V8's `code-size` are not worse |
| N6 | arm64, WebAssembly, Windows, link-time optimization; the old half and the translations go | no old file is left |
| N7 | `-O3`: what is gained when time is allowed | each pass helps two unrelated programs |

N1 is worth having without the rest.  N2 is not, so N2 and N3 stay a draft until the trial has answered.

**The trial passes** if passes and inlining at `-O1` cost at most 1.3 G on Stockfish, where those of `-O2` cost 3.9 G
today, the programs are as fast as today's `-O1`, and the new code is shorter than what it replaces.  If it costs more than 2 G, the
rewrite stops there, and N1 and N4 go on with today's representation.

## Risks

- **Small rules are lost.**  The 164 rows hold answers to real programs.  Each row that goes is checked against its shape
  tests and V8's counts; a rule without a test gets one before its pass is replaced.
- **Two back ends at once.**  A miscompile has to be fixed in both while N3 to N6 run.  So no new
  optimization goes into the old half from N3 on.
- **Debug values, exceptions, coroutines and inline assembly** touch every layer.  They are in N2's tests from the
  start, and not added later.

## To decide

1. Replace the representation as above, or go on with today's.  Proposed: replace it, with the trial as the gate.
2. The limits for each level.
3. Whether the old passes are frozen for new optimizations from N3 on.
