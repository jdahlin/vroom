# Plan: a new code generator, `-O0` first

Status: proposed 2027-01-02, for review.  Nothing in it is started.  What the owner has decided is marked so.  It takes the place of the
proposal of the same name in #2409, whose claims are checked [below](#the-earlier-proposal-checked).  The evidence is in
[research-codegen/](research-codegen/README.md); `[08]` is file 08 there.

**In short.**  Replace the machine layer first, and prove it at `-O0`, where its cost has nowhere to hide.  Then make `-O1` a real level.
Only then decide, by a trial, whether VIR's representation has to change.  Each old part is deleted in the step that replaces it.

## What the owner has decided

- A code generator that is typed, with described and perhaps generated instructions, and no comparison of strings.
- **`-O0` is the first step.**  It should match FTLC, and it verifies the architecture for speed.
- v++ works like FTLC over many sources: several on one command line, or through vbuild.
- From before, in [DECISIONS.md](DECISIONS.md): VIR for everything, no fallback; one table per CPU for its operations.

## Where we are

Behind the front end, user instructions in G, on x86-64 [01, 08].  Lowering to VIR is included.

| | v++ (2g) | FTLC | For the same work |
|---|---:|---:|---:|
| Stockfish `-O0`, 23 units / joined | 2.46 / 1.55 | – / 0.32 | 4.9x |
| Stockfish `-O2`, 23 units / joined | 6.17 / 5.33 | – / 2.19 | 2.4x |
| SQLite with its shell, `-O0` | 3.62 | 0.69 | 5.2x |
| SQLite with its shell, `-O2` | 18.01 | 5.18 | 3.5x |

Main without #2409's changes is dearer: 1.67 G for the joined `-O0`, 8.79 G for the 23 units at `-O2`.

**What shapes the plan:**

1. **`-O0` has no single culprit** [08].  It costs 62,000 instructions a function and 10,000 a VIR instruction, over nine stages.
   FTLC takes about 1,500 for each instruction of its own IR.
2. **Lowering to VIR alone is 0.44 G of the joined `-O0`**, more than FTLC's whole back end (0.32 G) [08].  The budget has to contain it.
3. **Local repairs reach about 1.2 G of 1.67** (INFERRED, [08]).  The rest is structure: a pass's output is a renumbered copy, one
   allocator serves every level, and a function goes from VIR to records to items to bytes.
4. **`-O1` is not a level**: 99 % of `-O2`'s back end on SQLite; gcc's is 41 %, clang's 77 % [03].
5. **Runs that change nothing are 90 % of pass runs but 27 % of pass cost** [08].  What counts at `-O2` is the cost of a run that does
   change something.
6. **Our passes are narrow, not many**: five general mechanisms cover 47 of 109 [03].
7. **57 of 263 logged miscompiles come from VIR or behind it, 34 of them from selection or later** [05].  Of the 57, one
   constructor, accessor or table would have stopped 30, a checker 11, a type alone 2.
8. **Nothing guards compile cost.**  `vbench` went on 15 December; SQLite's `-O2` is recorded at 11.2 G on 23 December and 24.3 G on 29 December [04].
9. **Joining units is a front-end gain**: 8.5x there, 1.6x behind it at `-O0`, 1.16x at `-O2` [02, 08].

## The design

### What stays

VIR as a language: operations, types, text form, interpreter, verifier, `vir-equiv`.  `FunctionBuilder` as the one entrance for C, C++
and Rust.  The object writers.  Every run suite and shape test.  All of these have bugs or safe changes to show for themselves [04].

### One description of each instruction

Per target, a `constexpr` table in C++, one row per instruction: its operation as an enum; for each operand the register class, the width,
read, written or both, and what happens to the rest of the register; flags read and written; which immediates fit; the encoding; and the
mnemonic for `-S`.  Explicit as well, as today's descriptors and clean-ups ask for them: registers read or written without being named
(x86-64's one-operand multiply), operands tied to each other, memory read or written, whether it can trap, and control flow.

- The row describes the form.  What one use of it adds, such as volatile, the symbol or the unwind target, is in the record.

- The allocator, clean-ups, encoder, printer and assembler read the row.  None keeps a list of its own.
- Instructions are made by a builder typed from the row, so a wrong operand class doesn't compile.  A toy of 4,000 rows cost 2.2 G in v++
  for each unit that includes it [06]: the table is read in few units.
- **No raw instruction words and no mnemonic as identity.**  Both miscompiles of #2406 are in code that builds words [07].
- **Text is made for `-S` and read for inline assembly, never in between.**  Today 12 to 13 % of x86-64's instructions are printed and
  parsed, at five times the cost of a record [06], and all of arm64's with unwind tables on (#2411).
- x86-64 and arm64 are designed together: pairs with two results, modified operands, limits on immediates and the reach of branches are
  cases that x86-64 does not show [07].
- WebAssembly uses the table for its instructions, and leaves the common path before register allocation.
- Encodings are checked against bytes that are checked in, made once by another assembler.  Bytes can't show a wrong effect, so the allocator's
  and the clean-ups' questions have tests of their own: a load whose result is dead but may fault, a multiply's high half.  No test runs clang.

### `-O0`: one walk from VIR to bytes

1. **The builder makes what today's `-O0` passes make**: it folds constants, and no lowering relies on `slot-forwarding` or `dead-stores`.
   Locals stay in slots, for the debugger.
2. **Only a function that needs it is changed after it is built** ([below](#what-can-only-be-done-after-inlining)).
3. **One pass over the function** finds the last use of each value, the loops' extents, which values live across a call or into a landing
   pad, and an upper bound of the function's size.
4. **One walk** chooses the instruction, gives registers as it goes, folds an address into its access, and writes bytes through the table's
   encoder.  Unwind, line and exception tables are written as bytes in the same walk.

Everything is written to buffers of the function.  They join the section when it is finished.

#### When an offset is final

An offset is final when it is written; nothing is relaxed afterwards.  The upper bound from step 3 picks the form of branches for the whole
function: on arm64 `tbz` only if the bound is below 32 KB, a conditional branch only if it is below 1 MB, and else the inverted test over a `b`.
x86-64 has 32-bit branches at `-O0`.  Branches forward are patched in place and never grow.  So line, unwind and exception tables can
be written at once.  FTLC does a variant: it writes the function again in a long form when a branch didn't reach (`long_` in its arm64 `codegen.cpp`).
Text of inline assembly is bounded by its lines; a directive that can make more than that is assembled first, and its size is known.

#### When the frame is final

The frame's size is known after the walk, and nothing in the body depends on it:

- Slots and spills are addressed from the frame pointer, and get their place when they are first used.
- Registers that a function must preserve are used only where step 3 sees a need, as inline assembly that names one.  Which ones are saved
  is known before the walk.
- The epilogue takes the stack pointer from the frame pointer, in the form that Windows' unwinder accepts.  It doesn't contain the size, and a
  `musttail` call uses the same.
- **The prologue is written last**, into space reserved in front of the body for its longest form, and ends where the body begins.  The
  function's symbol is at its first instruction.  A frame that passes 4,096 bytes on Windows gets its probe there, and the unwind codes are made from
  the prologue that was written.  Offsets in tables are kept from the start of the reserved space until then.

What this costs in code is padding in front of functions, and a frame pointer at `-O0`, which clang has as well.
Not verified: that Windows' unwinder takes a frame pointer set before the stack is allocated.  Experiment B tests it.

#### Values on the way to a landing pad

An unwind edge has no place for moves (`vir/register-allocation/edge-moves.cpp`).  So a value that lives into a landing pad has one
home, a spill slot, and is stored there where it is made.  The pad reads it from there.  All `invoke`s that share the pad agree by that rule,
whatever is in registers at each.  Other blocks' parameters get fixed homes in the same way, but their moves are on the edge.

#### What can only be done after inlining

An `always_inline` function may have an operand of `asm` that is a constant only in its caller, and a call with the attribute `error` may be
gone once a condition is known.  The builder sets a bit for a function that has one of these: a forced inline, an `asm` operand that must be
constant, a call with `error` or `warning`, or a question such as `__builtin_constant_p`.  Only these functions get, in this order:

1. forced inlining, callees first;
2. constants carried through values and through slots that are written once;
3. the questions answered, then constants again, and dead paths removed;
4. the final errors, as `codegen/vir/late-errors.cpp` gives them today.

Nothing is refused while a callee is built.  All others go straight from the builder to the walk.

#### What the walk leaves for checks and for the debugger

Writing bytes at once would lose which register held which value.  The walk therefore keeps a log of the function: an entry when a value gets a
home, is stored, loaded again, moved, or loses its register at a call, with the offset.  Two readers use it, as both use the allocation today:

- The allocation check, which goes on running in every compile.  It follows the log, and the operands that the walk wrote, against VIR.
- Debug locations with `-g`.  Most locals are in slots and need one entry; the log is for what isn't.

Its cost is part of every limit for `-O0`.

#### Why this can work

TPDE is built like this and is published as 12 times (x86-64) and 19 times (arm64) faster than LLVM's `-O0` back end, for code about as
fast [03].  FTLC's `-O0` is one walk and one scan as well [01].

**It is not a second back end.**  The table, the encoder, the object writer, the calling conventions and the frame are the ones every level
uses.  Only the allocator and the passes may differ between levels.  Otherwise a fast `-O0` proves nothing about the rest.

A function with something rare (a coroutine, `asm` with many constraints) goes through the same walk.  What the walk can't do is an error
until it can; the old path isn't a fallback.

### `-O1` and up

- **`-O1`**: inlining, promotion of slots, one ordered walk of the simplifier, clean-up of the control flow, then a real allocator and block
  placement.  In LLVM the inliner and four such passes, once each, come within 4.5 % of `-O2`'s cycles at 52 % of its compile cost
  (four small programs, [03]).
- **No fixpoint.**  LLVM went back to one iteration and saved 4 %; another was needed in 0.04 % of cases [03].
- **Passes ask cheap questions first**, as FTLC's do; a checked build runs the skipped ones and fails if they change something [01].
- **`-O2`**: general mechanisms in place of narrow passes: selection by patterns, one owner of addresses, one clean-up of control flow, one
  motion out of loops, recurrences of loop values.
- **The machine half comes before new IR passes.**  In clang a fast allocator costs 65 % in cycles, no tail duplication 12.5 % (mostly
  one program), no block placement 7.9 %, no scheduler 0.2 % [03].  So no scheduler is planned.
- **What sema knows is handed over for better code**, not for speed: a callee that can't throw, `noreturn`, a `this` and references that
  aren't null, the member of an access [02].
- **Code is judged by cycles and instructions.**  Instructions alone misled at least twice (`388f81d6be`, #2410).

### Types

- An index type each for values, blocks, slots, symbols and registers; an instruction's raw fields are private, and read through a view of
  its operation.  This is for reading and for changing the layout later.  The log doesn't support it as protection: mixed-up indexes caused 0 of the 57 [05].
- What does protect: each fact stated once, and a check of the final machine code (#2195).
- Views have a price: 27 instructions for 21 in v++'s own code, and up to 83 % more work to compile, on a worst-case file [05].  They are
  measured with v++ before they are used everywhere.

### Many units in one process

Most of the gain is sema's, so the larger part belongs in [PLAN-header-sharing.md](PLAN-header-sharing.md).  This plan makes sure that code
generation doesn't stand in the way: a lowered function refers to symbols by an identity that isn't an index into one unit, and its lowering
doesn't depend on what was lowered before it.  Link-time optimization already renumbers such references, but leaves out the shared inline functions [02].

- **Several sources on one command line** become one program with one output.
- **vbuild** needs one object per source and rebuilds what changed.  FTLC is no model here: its `-c` stores source text [01].

**Sharing finished functions isn't part of this plan.**  A stable identity of symbols isn't enough for it.  The key would also hold the target's
features, every option that the builder or the back end read, and the bodies, constants and local objects that the function refers to, by content.
Report 02 lists what is per unit today.  Two tests are wanted whenever it comes: two units with a static helper of one name and
different data, and a rebuild where one unit's target features changed.

## Steps

One step at a time lands on main.  A step ends when what it replaces is deleted.  Each gets its issue when the plan is accepted.

| Step | What | Done when |
|---|---|---|
| G0 | **Guard, baseline and two experiments** | limits run in CI, and the experiments have answered |
| G1 | **Instruction tables** | x86-64 and arm64 objects made without text |
| G2 | **The new `-O0`** | within its limit, and the old `-O0` path is gone |
| G3 | **One machine layer for all levels** | the old records, encoders and printers are gone |
| G4 | **A real `-O1`** | on today's VIR, by choosing passes |
| G5 | **Trial of a new representation** | it beats G4, or it is dropped |
| G6 | **`-O2` from general mechanisms** | each deletes the narrow passes it covers |

### G0: guard, baseline and two experiments

- A `vtest` suite with limits on the **total** user instructions of a compile, for each input and level: SQLite with its shell, joined Stockfish
  and tramp3d, at `-O0`, `-O0 -g`, `-O1` and `-O2`.  Limits only go down.  Peak memory has limits too.
- It also records VIR instructions where lowering ends, and the cost for each.  That is for finding causes and has no limit: it gets worse
  when fewer instructions are built, and better when useless ones are.
- Inputs are pinned by version, flags and headers.  The headers alone moved the front end's cost on Stockfish from 15.9 to 56.9 G [08].
- #2409's speed changes land, as they are the baseline to beat.  The sign fix of #2406 lands by itself.  The rest of #2406 is decided on, since
  16 of its 32 commits are rules in passes that stay until G6.
- The check of machine code after the last clean-up (#2195).

**Experiment A: how cheap can lowering be?**  On joined Stockfish it is 307 M for walking the tree, 66 M for names and 66 M for the builder [08].
Without the last two, the walk alone is still twice the aim of 140 M.  The experiment profiles the walk, tries the two or three largest
causes, and says what is reachable.  FTLC lowers the same program in about 50 M, recorded on an earlier version.  The answer sets the limit for lowering in G2.

**Experiment B: does the walk hold together?**  A prototype on x86-64 and arm64, with hand-written rows for the few instructions it needs.  It may be
thrown away.  One function has all of this at once: a forced inline whose `asm` operand becomes constant, calls under register pressure,
two `invoke`s with different pressure that share a cleanup, and debug locations of a value over a spill, a call and a reload.  Beside it:

- a function above 1 MB on arm64, with conditional branches over all of it, line tables and exceptions;
- frames just below and just above 4,096 bytes on Windows, where the last spill makes the difference, and a `musttail` call in each;
- a constant operand that stays unknown, and must still be refused;
- `slot-forwarding` and `dead-stores` switched off one at a time, over the run suites, to see which lowerings rely on them.

It measures the cost of the log and the check for each VIR instruction.  **If B can't be made to work, G2 isn't started** and the plan is changed.

### G1: instruction tables

- The table and its typed builders for both CPUs, fed by today's lowering.  One kind of instruction at a time moves over, and its old
  encoder, printer row and operand lists go with it.
- x86-64's vector operations get an enum instead of a mnemonic.
- Unwind and exception tables are written directly, arm64's too (#2411).
- **Gate:** where no change is meant, the whole object says the same: `.text` byte for byte; relocations by section, offset, kind, symbol and
  addend; symbols with binding and size; and unwind and exception tables decoded to ranges, rules and targets.  A call of the wrong symbol has the
  same `.text`.  A call to another unit, a load through the GOT (two relocations on arm64) and a throwing call with a cleanup are among the cases.
- No instruction is parsed in a `-c` compile without inline assembly.

### G2: the new `-O0`

The machine layer and lowering have limits of their own, so that one can't hide the other:

| Limits, G, joined Stockfish, x86-64 | Today (main) | Land | Aim |
|---|---:|---:|---:|
| **Machine layer**: from finished VIR to the object | 1.23 | 0.35 | 0.26 |
| **Lowering** to VIR, set again after experiment A | 0.44 | 0.25 | 0.14 |
| Together (FTLC: 0.32) | 1.67 | 0.60 | 0.40 |

- **G2 lands on the machine layer's limit.**  Lowering that misses its own is further work in the front ends, and doesn't make the new path fail.
- SQLite with its shell gets its limits in G0, when main is measured: 2g is at 3.62 G and FTLC at 0.69 G.  Proposed together: land 1.30, aim 0.85.
- These are targets, not estimates.  The aim is FTLC's cost and a quarter more, for what it doesn't do: real objects with symbols and
  relocations, and unwind tables without `-g`.  What that work really costs was not measured.
- The log and the allocation check are in these numbers.
- `-O0 -g` gets a limit of its own.  Today it adds 1.2 G on joined Stockfish and 2.5 G on SQLite, much of it text [08].
- **The code isn't slower than today's `-O0`**, in cycles, over the speed suite.
- Order: x86-64 and arm64 on Linux; then macOS and Windows; WebAssembly last.  The old path goes when the last one is over.
- **It stops** if the machine layer is above 0.55 G on joined Stockfish when x86-64's run suites pass.  Repairs alone are thought to bring it from
  1.23 to about 0.75 G, so a new path has to be clearly better than those.

### G3: one machine layer

- `-O1` and up select into the table's records, with today's allocator.  Printing, clean-ups and frames are moved or deleted.
- **Gate:** compile cost not higher, code not slower, V8's code size not larger, all run suites at every level.

### G4: a real `-O1`

- Today's VIR, with a short list of passes chosen by leaving each out and measuring.
- **Gate:** the back end at most half of `-O2`'s; code at most 5 % slower in cycles than today's `-O1`.  Whether 5 % is right is for the owner.

### G5: trial of a new representation

- The same passes as G4 on a VIR where a value keeps its number, a block has an ordered list, and an edit touches what it changes.  Tried
  with use counts and with use lists: nobody has published what the lists cost by themselves, and we have never had them [03, 04].
- It is a branch until it has answered.  **It lands if all of this holds; otherwise it is dropped**, and G6 goes on with today's VIR:
  - passes and inlining cost at most 70 % of G4's;
  - the whole back end, lowering included, costs at least as much less in G as the passes do, so that the cost of keeping uses can't move into building;
  - peak memory isn't higher than G4's by more than 5 %;
  - the code is as fast, and there are fewer lines.
- The absolute limits are written here when G4 is done.  The 1.3 G of the earlier proposal was for the passes of that time, before G4 has
  removed any, and says nothing about this gate.
- Why it comes late: #2409 took 2.5 G from the back end without it, and G4 shows which passes there are to speed up.

### G6: `-O2`

- One mechanism at a time, most used first.  Each pull request names the passes it deletes, and holds their shape tests.
- One interface for "which store does this load see".  LLVM's newer form of it made its load elimination 2.2 times dearer, and it is
  off by default there [03], so the interface comes first and the algorithm is measured.
- Limits for `-O2` are set after G4, when it's known what a level costs.

## Rules while it runs

1. **No two paths for long.**  Main gets 31 to 164 commits a day in this code [04].  A replacement that isn't done within days is split.
2. A rule that goes is held by a shape test or a count first, or the pull request says why it isn't needed.
3. The kernel and the ports run early.  For C's lowering they found eight bugs before the merge, three of which no suite had [04].
4. Cached analyses are recomputed and compared in a checked build.  No type catches a stale one [05].

## The earlier proposal, checked

| Claim in #2409 | Result |
|---|---|
| Pass runs, visits and the stages of `-O2` | Right, but for the object: 0.41 G, not 0.27 [08] |
| Idle runs are the cost to remove | Wrong: 27 % of pass cost [08] |
| Editing in place saves at most 0.37 G | No ceiling: `finish` costs 0.70 G on Stockfish and 2.7 G on SQLite, gross [08] |
| Back end 6.02 against FTLC's 2.03 G | About 0.84 G is repeated work, 0.16 G accounting, 3.0 G cost for the same work [01] |
| Facts the front end knows are worked out again | True, and cheap: escapes 1.2 %, loops 0.4 %, names 0.9 % [02] |
| Most open rows of the miscompile log ask for the machine table | Wrong: 5 of 27 open rows do, and 3 partly [05] |
| The design stops miscompiles | 8 of 57 clearly, 11 perhaps [05] |
| FTLC supports the design | Partly: value identity yes; worklist, kept use lists and a typed table no [01] |
| The levels hardly differ | Right [03, 04] |
| `FunctionBuilder` can stay | Right, with variables, block parameters and facts about calls added [02] |
| Old and new halves translate to each other until the end | Not kept: no replacement here has done it, and two halves through N6 is the largest risk [04] |
| arm64, WebAssembly and Windows last | Changed: arm64 shapes the table from the start [07] |

## Risks

- **Lowering is a third of the `-O0` budget and lies in the front ends.**  If it stays at 0.44 G, FTLC's number can't be reached whatever the
  machine layer does.  Experiment A says so before G2 starts.
- **`-O0` proves the machine layer, not the optimizer.**  Values, edits and passes are first tested in G4 and G5.
- **C++ users see little of `-O0`'s gain at first**: the front end is 86 % of Stockfish's 23 units at `-O0`.  C users see it at once.
- **What sits across every layer**: debug values, exceptions, coroutines, inline assembly and `always_inline`.  Experiment B has them from the start.
- **The rules for frames and homes cost code quality at `-O0`**: a frame pointer, and a store for each value that lives into a landing pad.
  The speed suite decides if that is acceptable.

## Questions for reviewers

Please try to show that these are wrong, with a measurement or a line of code.

1. Does a rule under [`-O0`](#-o0-one-walk-from-vir-to-bytes) fail for some construct: `asm goto`, `setjmp`, `alloca`, over-aligned locals, 128-bit values,
   variable arguments, or Windows' unwind codes with the prologue written last?
2. Is the log enough for the allocation check, or does the check need more than it has?
3. Is the bit for functions that need work after inlining complete?  What else is decided only then?
4. Is one table row enough for x86-64's memory forms and prefixes, arm64's pairs and modified operands, and the assembler's needs?
5. Which of the 57 miscompiles would this plan still let through, and what does it add?
6. What do objects and unwind tables cost FTLC when it makes them (`-g`)?

The first review (2027-01-02) asked for the experiments, for separate limits, and for the rules on offsets, frames, landing pads, inlining, checks,
relocations and reuse.  It supported tables before the walk, and the representation last.

## For the owner to decide

1. The limits of G2, and whether "match FTLC" means its number or its number with the allowance above.
2. How much slower `-O1`'s code may become for half the compile cost.
3. Whether #2406 lands before G1.
4. Whether narrow passes at `-O2` are frozen from G4 on.

## What was not measured

arm64, WebAssembly and Windows compile cost by stage; several threads; kernel time; code quality on large programs under a short `-O1`;
the real cost of use lists.  Cycles came from a shared machine.  Who caused a miscompile and what would have stopped it is one reader's judgement.
