# Plan: invariants in the structure, not in conventions

Open steps with an issue: [#2105](https://github.com/jdahlin/vroom/issues/2105), [#2194](https://github.com/jdahlin/vroom/issues/2194), [#2195](https://github.com/jdahlin/vroom/issues/2195).

Status (2026-12-24): IV0, IV1, IV2, IV4 and IV9 done, IV8 in part; IV3, IV5,
IV6 and IV7 open.  The last section has the details.

`PLAN-robustness.md` makes a bug end as an internal error instead of a
miscompile: checks in every build, one error path, bounded recursion,
containment.  This plan goes one level up: it changes the structure so that
the classes of bugs those checks catch cannot be written.  Where a step of
the robustness plan already covers part of a class it is named, not
repeated.

## The trigger

liblzma's decoder, built by vcc, crashed at `-O1` and up (fixed in
ae7b7f245, PR from `chore/remove-old-harnesses`).  Promoting one slot in
`lzma_decode` raised register pressure; the allocator then moved the first
projection of an 8-output inline asm into `rbx`, which still held a later
output (the input pointer).  The outputs of a multi-result instruction live
in fixed registers "until their projection": a state the liveness model
does not record, so every path that chooses a register must know about it
by itself.  The fix protects two such paths.  The verifier and
`-fvir-check` (on in CI since R6) were both silent.

## The classes

Every defect of the 2026-12-06 code generation review, and the liblzma bug,
falls in one of six classes:

| Class | Instances |
|---|---|
| A. **State outside the model**: a fact the code relies on that no data structure records | liblzma (outputs pending until their projection); arm64's allocator not told about returns-twice calls (fixed); folds after allocation the checker does not see (`address-folds.cpp`) |
| B. **Parallel code that drifts** | that guard on x86-64 only; returns-twice names listed three times; eight store-forwarding and dead-store mechanisms (fewer now) |
| C. **A check that shares the checked code's view** | `-fvir-check` silent on liblzma |
| D. **Weak types at interfaces** | a block passed as a span length; a 16-element buffer overrun; upper bits of a register assumed |
| E. **State saved by hand** | 35 members of the analysis saved, others not; refusals cut off in trials; a list grown inside its own loop; sema's on-demand definitions inheriting the state of their use (2026-12-24) |
| F. **Unbounded resources** | recursion without a bound (robustness R3) |

## Rules

These hold for new code from now on and are what the steps migrate to.

1. **Everything the compiler relies on is in the IR or in the target
   description.**  A value is live from its defining instruction; a
   property of a call (returns twice, clobbers, constraints) is a field of
   the instruction, set once.  No list of names, no "until X happens".
2. **One implementation per concept; targets differ only as data.**  A
   target contributes a description (registers, classes, callee-saved,
   constraint classes, immediates, the returns-twice policy) and the
   instruction patterns; shared code reads them.  A fact two lowerings
   both need is computed once (robustness R10).
3. **A checker never reads the checked code's intermediate data.**  It
   rebuilds what it needs from the input (the VIR, the asm constraints as
   parsed) and checks the output (the final code).
4. **Wrong use does not compile.**  Indices of different tables are
   different types; a buffer of fixed capacity is a type whose append can
   fail; widths and extension state are in operand types.
5. **State is saved and restored as a whole**, by a scope object; a trial
   has three outcomes (robustness R8).
6. **Every bug fixed starts an audit of its class.**  The fix names the
   rule that was missing; the commit or plan names the siblings searched
   and found.  The classes and their audits are recorded in this file.

## Steps

### IV0 The class log

This file's "Audits" section: per bug fixed, its class, the rule, where
siblings were searched and what was found.  The liblzma bug is the first
entry.

### IV1 Why the allocation checker missed liblzma

Revert the fix on a branch, compile the liblzma reproducer
(`src/test/vcc/asm-outputs-across-call.c`) with `-fvir-check`, and find
why the check passes: which data the checker takes from the allocator
rather than from the VIR, and which parts of the final code (edge moves,
moves to callee-saved registers, asm projections) it does not follow.
Then make it independent (rule 3) and extend `viralloc`'s mutants
(`; MUTANTS: yes`, `vtest --tests -R vir-alloc`) with those parts.

Done when: with the fix reverted, the reproducer fails `-fvir-check`; each
blind spot found has a mutant that the checker catches.

### IV2 Fixed-register conventions, audited

The liblzma class's siblings: every place where a value sits in a fixed
register by convention between two instructions.  Call arguments and
results, x86-64 division (`rdx:rax`), shift counts (`cl`), tied and
early-clobber asm operands, multi-result calls, `cmpxchg16b`, returns
from `setjmp`.  For each: does every path that chooses a register (normal
placement, callee-saved moves, spill reloads, edge moves, rematerialization)
respect it?  Each one found broken gets a run test that fails without the
fix.

Done when: the list is in the audit log with a verdict per site.

### IV3 Multi-result values defined at the instruction

The structural fix for class A in the allocator: every result of a
multi-result instruction is live from that instruction, a projection is a
rename with no position, and the registers of pending results are ordinary
interference.  `alloc_pending_projections` goes away.  The same for calls
with several results.

Done when: no allocator code mentions a projection except to read which
result it names; IV1's checker and IV2's tests pass.

### IV4 Generators for multi-result and constraint shapes

Random inline asm with 1-10 outputs, early-clobber, tied, `+r` and memory
operands, under register pressure, in loops with values live across edges
and calls, with bodies that make each write observable; compared at `-O0`
to `-O3` against clang on both targets (a `vtest gen` family, not a new
script).  A coverage table lists which IR features each generator reaches.

Done when: the generator finds the liblzma bug with the fix reverted.

Built: `vtest --gen asm-shapes [x86-64|aarch64] [SEED]` writes one program,
`vtest asm-random` builds and runs 48 of them, each as C and as C++
(`--set asm-random.programs=N`, `--set asm-random.seed=N`, `--qemu` for arm64).  The oracle is the
generator's own integer model of each template, not clang: the programs check
themselves, so a run needs no reference compiler.

#### Which IR features each generator reaches

Measured 2026-12-15 on VIR after `canon` at `-O2` (C inputs) or on the `.vir`
files.  yes: reached; -: never.  Checked by: what a wrong result is compared with.

| Generator | Checked by | Integer arithmetic | Memory | Atomics | Calls | Loops, block parameters | asm, `asmgoto`, `proj` | Floating point | Vectors | Exceptions |
|---|---|---|---|---|---|---|---|---|---|---|
| `asm-random` (any seed; 200 read) | run, the generator's model | add, sub, mul, umulhi, udiv, and, or, xor, lshr | load, store, over-aligned slots | axchg, axadd, acas, aload | direct | yes | yes | register operands only | - | - |
| `vir/virgen` (101 stored units) | the verifier, round trip | yes, no sdiv, srem | slots | - | - | yes | - | - | - | - |
| `vir/exposure` (26 stored units) | the verifier (escape rules) | - | load, store, escapes | - | - | yes | - | - | - | - |
| `vir-mutate` (any seed) | no crash | the units of `src/test/vir`, corrupted | same | same | same | same | same | same | same | same |
| `gen memory-cells` (one stored file) | run, the generator's model | add, mul, xor | load, store, memset | - | direct | yes | - | - | - | - |
| `gen builtin-tests` (one stored file) | run, the builtin registry's model | shifts, clz, ctz, bswap | - | - | - | - | - | - | - | - |
| `bitint/generated` (stored) | run, an integer oracle | library calls only | load, store, memset | - | direct | yes | - | - | - | - |
| `bflayout`, `ldconst` (stored) | clang's answers, stored | layouts and constants: no code | | | | | | | | |

No generator that checks results reaches: sdiv, srem, urem, rotl, smulhi,
popcnt, fcmp, select, any floating arithmetic or conversion, bitcast, memcpy,
afence, any vector op, switch, ibr, alloca, setjmp, va_arg, TLS, x87, invoke and
landing pads.  Those have handwritten tests only; the next
generator belongs there: vectors and floating point first, they are in the
same allocator and moves.

### IV5 Target description

One table per target that shared code reads: register classes,
callee-saved and argument registers, constraint letters, immediate forms,
the returns-twice policy, which allocator options apply.  The arm64 and
x86-64 `function.cpp` files lose the logic they duplicate.

Done when: `arch/*/vir/function.cpp` contain no allocator policy; a fix
to one target's policy is a table edit.

### IV6 Index types

`BlockIndex`, `InstructionIndex`, `SlotIndex`, `ValueIndex`, `RegisterIndex`
as distinct types in VIR, its passes and the allocator; a raw integer
becomes one only where it is minted by its table.

Done when: VIR's public interface takes no bare integer index.

### IV7 One alias analysis

Every store-forwarding and dead-store mechanism asks `vir/alias.cpp`
(robustness R7 has the list of eight).  Done when the others are gone.

### IV8 Checks at every boundary

A verifier at each IR boundary: the semantic tree (exists), VIR after
every pass (exists, opt-in), the machine code after allocation (IV1).
Robustness R6 turns them on by default; this step adds the boundary that
has none: the machine records after the record clean-ups.

### IV9 Every pass compared with the interpreter

A pass that keeps the verifier happy can still change what a function does.
`vtest vir-equiv` and `vir-equiv-a64` compile the C and C++ suites with
`-fvir-dump-after=all` and run each function in VIR's interpreter before and
after every row of the pass table that changed it; the logs must be equal
(SPEC-vir 13.9).  No pass is named in the suite, so a new one is checked from its
first commit, and a row that no function shows to be right fails the run: it needs
a source in `src/test/vir-shape`.

Status (2026-12-15): done, CI's `passes` job, both targets at `-O0`, `-O1`
and `-O2` (`-O3` has the same pipeline).  5408 sources, 28,700 functions at `-O2`
on x86-64, 0 differ.  Five mutants, one each in unroll-two, if-conversion,
dead-stores, slot-forwarding and simplify, were each caught with the pass's name.
It found no wrong pass, and two gaps in the tests: nothing had `unroll-two`
change a function (now `vir-shape/unroll-two.c`), and what it cannot see:

- the rows on x86's own instructions (`x86-operators`, `x86-vector-elements`):
  the interpreter does not run `Op::X86`; they are verified only;
- functions with `asm`, `va_arg`, `setjmp`, or undefined behaviour on the drawn
  arguments, and runs past 50,000 instructions (about one change in eight);
- folds of `strlen`, `strcpy`, `strcmp` and `memcmp` and of loads from string literals,
  as the dumps do not hold the literals; calls that tail recursion made a loop;
- what comes after VIR: lowering, allocation, encoding (`checks`, `asm-random`).

The runs' inputs matter as much as their number.  With random bytes in memory,
a loop whose bound is loaded runs into the step limit, and a wrong bound seldom
changes the result: `hoist-loop-addresses` of PR 1397 made an index's `ext.4u` an
`ext.1u`, which the suite called equal.  Of a function's 8 runs, 6 now have
small numbers in memory and 0, small or above 255 as arguments
(`RunOptions::small_word`).  That finds the bug in functions the suites
already had; `src/test/vir-equiv/lost-width.txt` keeps it found.  It is still a test on
drawn inputs, not a proof: in `x64_vir_stack_object_size`, the function the bug was
reported in, 64 runs do not show it.

## Order

IV0, IV1, IV2 and IV4 first (they find the hidden bugs, cheaply and in
parallel), then IV3 (it removes the liblzma class), IV5, IV6, IV7, IV8.

## Audits

### liblzma: pending asm outputs overwritten (2026-12-15)

Class A.  Rule 1: a result is live from its defining instruction.  Fix
ae7b7f245 locks pending projections' registers on two paths; the
structural fix is IV3.  Siblings: IV2.  Checker blind: IV1.

### The allocation checker's blind spots (IV1, 2026-12-15)

Class C.  Rule 3.  `vir/register-allocation-check.cpp` walked the final edits,
edge moves and registers, but defined a value where the allocator does: a
`proj` wrote its register at its own instruction.  The move that destroyed a
waiting output was followed, and then the `proj` put the right value back.
The test for a hole is a mutant the checker passes
(`src/test/vir-alloc/`, `; MUTANTS: yes`); the old checker caught 0 of the 32
in `asm-results-across-call.vir` (allocated without the fix) and `pending-results.vir`.

| Blind spot | What the checker does now | Mutant |
|---|---|---|
| A multi-result instruction (asm, call, invoke) was skipped, each `proj` defined at itself | each `proj`'s register holds it from the producer on; the `proj` changes nothing | `result` |
| The same over an invoke's normal edge: moves on it in front of the `proj`s | the same state goes through the edge's moves | `edge` |
| Parameters defined at their `param` | in their registers from the function's entry | `parameter` |
| A landing pad's exception, selector and clobbers applied at the `landingpad` | at the block's entry, in front of its edits, where the unwinder enters | `pad` |
| The value an edit or edge move names was ignored; the x86-64 lowering copies at that value's width and class | a move whose source holds another value moves nothing known | `moved` |
| Spill slot sizes | each value stored fits its slot | `slot` |
| A moved or reloaded value's register class; a `proj` the target gives no register | both are errors | none: the allocator cannot be mutated into them without another error |

Followed before already: moves to callee-saved registers, edge moves in
order with their scratch registers, early clobbers of the target's
constraints, the callee-saved set.  An asm's `&` is not among the constraints:
the library (`assembly-code.cpp`) gives every operand a register of its own.

Still trusted: the target's `fixed` hook, with the registers the builder
wrote into an asm's descriptors (nothing compares them with the constraint
strings); what the lowering does after allocation (the address folds,
temporaries for slot-to-slot copies, the prologue's place).  The second is
IV8's machine-code check.

### Fixed registers by convention (IV2, 2026-12-15)

Class A.  Every place where a value sits in a fixed register between two
instructions, read against each path that chooses a register, then run:
vcc at `-O0` to `-O3` with `-fvir-check`, x86-64 and arm64, against clang.
"Read": by reading only, or beyond what the programs aim at.

| Site | Verdict |
| --- | --- |
| Pending results of a multi-result instruction: placement, moves to callee-saved registers | fixed (ae7b7f245) |
| Asm operand bound to the lowering's scratch (x86-64 r11; arm64 x16, x17) | fixed: an output or input was homed there and lost at the next division, atomic or constant |
| Asm operand bound to the frame's register (r12 in a realigned frame, x29) | fixed: the frame was lost, a crash |
| Asm that clobbers r12 in a realigned frame, asm goto too | fixed: the same crash |
| Asm operand bound to r10 (scratch only when the allocation is repeated without it) | suspected by reading, no program found; goes through a stand-in with the others |
| Asm operand bound to x18, x30 | no failure seen; stand-ins too, as the allocator may not hold them |
| x86-64 symbol address with an addend past 32 bits, made in the scratch itself (stack argument) | fixed: the addend overwrote the address |
| The same made in another register while r11 holds an asm input | fixed, with the stand-ins |
| x86-64 GOT symbol with an addend made between a compare and its branch | suspected (`add` wrote the flags), no program found; now `lea` |
| Call arguments: registers, stack (through the scratch), an indirect callee in r11 | safe |
| Call results: one, two registers, HFAs, mixed classes, across later calls | safe |
| Incoming parameters until their `param`; variadic save area | safe, read |
| Invoke results, landing pads (rax:rdx, x0:x1) | safe, read (and the `eh` suite) |
| x86-64 `div`/`idiv`/`mul` (rdx:rax) | safe |
| Shift counts (`cl`) | safe |
| Tied, early-clobber, `+r`, fixed-letter and flag-output asm operands; one value in several fixed operands | safe |
| `cmpxchg` (rax); `cmpxchg16b` through an `A` operand (rdx:rax, rbx, rcx) | safe |
| arm64 exchange, add and compare-and-swap, with and without LSE (x13-x17) | safe |
| `setjmp`, `__builtin_setjmp` (x86-64) returns; values live across them | safe |
| `rep movs`/`stos` (rdi, rsi, rcx, rax), stencils (rdi), TLS call sequences | safe, read |
| Edge parallel moves: cycles through r11/xmm15, slot to slot | safe, read |

Rule 1 again: a register is either the allocator's or the lowering's, never
both.  A register variable now gets an allocatable stand-in
(`asm_stand_in_bits`, `VIR_ASM_STAND_IN`); the lowering moves it to and from
the real register around the template, which the asm clobbers.  Tests:
`src/test/vcc/asm-reserved-registers.c`, `far-symbol-stack-argument.c`,
`src/test/cxx/run/asm-reserved-registers.cpp`.

The checker did refuse the r11 cases (`-fvir-check`: "result in register
byte 11"), but no test bound an operand there.

### asm goto, and fp in an asm (found by IV4, 2026-12-15)

- An input of `asm goto` in an output's register (tied, or by the same letter)
  was read as 0, in the C and the C++ lowering, which are separate code.  Class A: the output's
  in-out operand owned the register and the input's value was dropped.
  Tests: `src/test/vcc/asm-goto-input-in-output.c`,
  `src/test/cxx/run/asm-goto-input-in-output.cpp`.
- arm64: an asm that wrote x29 in a function without a call relied on the
  prologue to save it, which holds only for a leaf addressed from sp, and that was
  decided after lowering: a crash at `-O0` when lr was written too, an
  error above.  The asm now keeps x29 itself, always.  Test:
  `src/test/vcc/asm-fp-clobber-arm64.c`.

### Registers over an unwind on Windows (found by the checker in every compile, 2026-12-15)

Class A.  A Microsoft callee keeps xmm6-xmm15, so the allocator left a value there
over an `invoke`; a cleanup pad runs inside the unwinder (`runtime/seh-pad.S`), which does not
bring them back, and read something else at `-O2`.  The pad's constraint said so,
but it stood at the `landingpad`, after the moves that had read the registers.
The constraint also named rsi and rdi, which that runtime does bring back.  An
`invoke` now clobbers what its pad does not get.  Tests: `windows-unwind-registers-O*`,
`src/test/cxx/run/unwind-past-microsoft-call.cpp`.

## Status

IV0 done (this file).  IV1 done 2026-12-15: with ae7b7f245's allocator change
reverted, `-fvir-check` refuses the reproducer at `-O1` to `-O3` ("r3 holds
v14, not v17"), and `viralloc`'s mutants cover each blind spot (Audits).
IV2 done 2026-12-15 (Audits: 4 bugs fixed, 2 sites suspected and closed).
IV4 done 2026-12-15: with ae7b7f245's allocator change reverted, the default
48 programs (C only, the first version) had 34 failures at each of `-O1` to
`-O3` on x86-64; of 1000 programs 707 failed on x86-64 and 198 on arm64.
With the fixes, runs are clean on both targets.  Refusals left: #1947, #2151.
IV8 partly, 2026-12-15: the allocation checker is on in every compile, a failure
an internal error (PLAN-robustness.md R6); CI's `checks` job runs the verifier
after every pass over the C and C++ suites.

When the checks run:

| When | What |
|---|---|
| every compile | the allocation checker |
| every PR and push to main | x86-64 Linux `checks`: the verifier after every pass, C and C++ suites, `eh`, 48 fixed `asm-random` programs, `-O0` to `-O3`; `arm64`: the C suites and `asm-random` the same way |
| every PR and push to main | x86-64 Linux `passes`: IV9, both targets, `-O0` to `-O2` |
| nightly (`nightly.yml`) | `asm-random` with new seeds, 20000 programs a level on x86-64 and as many on arm64 |
| by hand, before a release | Windows: `gh workflow run msvc.yml --ref main -f image=$(.github/ci/image-tag.sh)` and `gh workflow run windows.yml --ref main` |

The Windows runs have the allocation checker, as every compile does, but not the
verifier; the C suites, `eh` and `asm-random` are not ported to that target.
