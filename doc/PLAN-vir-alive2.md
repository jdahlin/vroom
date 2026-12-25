# VIR's passes proved with Alive2

`virprove` takes the units a compile prints around each pass and asks
[Alive2](https://github.com/AliveToolkit/alive2) (Z3 underneath) whether the
function after the pass refines the function before it, for every input and
every initial memory.  It is translation validation: it proves what a pass did
to one function, not the pass.  It stands beside `virtest --equiv`, which runs
both functions in the interpreter on seeded inputs: that one takes any function
and can miss a bug, this one misses less and gives up on many functions.

## Use

```
git clone https://github.com/AliveToolkit/alive2 build/alive2    # then check out the commit in src/cmake/virprove.cmake
cmake --preset vcc -DVCC_ALIVE2=$PWD/build/alive2                # needs libz3-dev; no LLVM
ninja -C build/cmake/vcc virprove
v++ -O2 -fvir-dump-after=all -fvir-dump-only -S -o /dev/null x.c 2> x.txt
build/linux/src/virprove -j 6 x.txt                              # --pass NAME, --print, -v, --unroll, --timeout, --limit
build/linux/src/virtest --dump src/test/vir/pass/*/*.vir         # the same dump of the passes' own tests; --rules, --loops: generated ones
```

Off by default: nothing of vcc links it, and CI does not build it.  Exit status 1
when a change is refuted; 2 when a dump holds no function, a unit does not
parse or a checker fails.

`src/test/virprove/wrong/` holds wrong changes and `right/` right ones.  Each
file starts with the verdict it must get (`; expect refuted`, `; expect assumed:
REASON`), which `--expect` checks, so a pair that only runs out of time fails.
The tests are `virprove-wrong` and `virprove-right`, there when `VCC_ALIVE2` is
set.  A hole found in the translation gets its pair in `wrong/` with the fix.

## Verdicts

| Verdict | What it says |
|---|---|
| proved | The function after the pass refines the one before it |
| bounded | The same for executions within the unrolled loops (`--unroll`, 4 rounds; doubled up to 64 while no execution returns).  An early return is an execution that returns: a loop behind it is only checked for the rounds asked for |
| assumed | Proved, if what is printed with it holds (next section) |
| vacuous | The source function is undefined for every input: nothing was checked |
| refuted | A counterexample, printed |
| unknown | Out of time, or a counterexample that rests on an operation left opaque, on a number the model chooses, or on a slot others can reach (below) |
| unsupported | The translation does not cover the function |

What even "proved" does not say:

- Termination: Alive2 checks partial correctness.  A pass that makes a loop
  endless, or deletes an endless one, is not caught; nor is one whose loop runs
  more rounds than are unrolled where it ran few before.
- The translation itself (`src/bin/virprove/translate.cpp`) and Alive2 are trusted.
- The builder, the register allocator and the lowerings are not covered.

What an "assumed" proof rests on, all of it printed:

- *the alias tags the pass set are right*: tags are not translated.  A pass that
  uses one has no proof to find (unknown or refuted), but one that sets a wrong
  tag looks as if it changed nothing.  Not printed where the source has only that
  tag on the accesses of the same operation, type and width, or on those at the
  same address, where both functions write that address with constants only.
- *the caller reads as little of the result as the pass says*: the pass made the
  return's flag or the result's size narrower.
- *slots that share bytes are apart*: slots with overlapping hints are separate
  objects to Alive2.
- *outside memory is below 2^63*: Alive2 puts a slot of its own above and
  everything else below.  Printed wherever a function that has such a slot
  turns an address into a number, or a number into an address; most of these
  proofs do not need it.
- *no part of a pointer is written or read as a number*: a pointer in memory is
  no number to Alive2 unless the pair is translated so (next section).
- *an address made a number and a pointer again reaches what it did*: the pass
  folded `i2p(p2i p)` of a slot's or symbol's address to `p` (finding 2).
- *a pointer stays in the object it points at*, *a number made of one address
  stays in that object*: what a second check held to be so, after the first ran
  out of time (or, for the pointer alone, found a counterexample: outside memory
  is one piece in VIR, and objects in Alive2, where an access over the end of
  one into the next is an error).  A counterexample in which a *number* reaches
  another object stays a refutation (6.7).
- *loops are bounded*: also only for the rounds unrolled.

## VIR in Alive2's terms

VIR has no undef or poison (SPEC-vir.md R1), Alive2's IR has both.

| VIR | Translation |
|---|---|
| `nsw`, `nuw`, `exact`, `nz` | LLVM's flag, then an assumption that the result is well defined: VIR's UB is immediate |
| Shift count | Masked, as 7.x defines it; `INT_MIN / -1` is defined |
| Load | Each byte frozen, so an unwritten byte is one value (6.1); whole words when every access has one width |
| Pointers (6.3-6.7) | A parameter, a call's result and `i2p` are raw addresses into any exposed object; `slotaddr` and `symaddr` point into theirs |
| A pointer in memory | Its address, when either function has an `i2p` or mixes pointer and word accesses |
| Alignment flag | A promise: a misaligned access is undefined.  A symbol has the alignment that the source function claims on every path before anything that may not return; a larger claim is assumed of the address where the access is made |
| An integer of at most 4 bytes in a register | Its low half: the upper is unspecified (9), in arguments and results |
| Volatile, atomic, `barrier` | Calls that both functions make in the same order with the same arguments; they may not return, so none can be left out.  An atomic operation or `barrier` reads and writes everything others can reach (SPEC-vir 10.3); a volatile load sees what its address holds, a volatile store is an ordinary store as well |
| An exposed slot or argument in memory, in a function with a call or one of those | A named object of outside memory, by the id the dump gives the slot or the argument's number: the call may change it, and must find the same bytes in it.  Alive2 by itself lets no call touch a slot, and does not compare the function's own argument |
| An argument in memory | Its bytes |
| `memcpy`, `memmove`, `memset`, `memcmp`, `strlen` calls | What they do |
| Other calls | Unknown functions of their arguments and the exposed memory |
| `bitcast` between an integer and a float | Every bit is kept, where Alive2 lets a NaN change |
| x86 and crc operations | Opaque pure functions: a proof holds, a counterexample is reported as unknown |
| `switch` | Range tests |
| Exceptions, `fenv`, variadic functions, `alloca`'s stack restore | Unsupported |

A slot's address has another number in each of the two functions.  Call
arguments are compared by the slot they point into; an address stored in memory
cannot be, so a counterexample in such a pair is reported as unknown; the same
goes for a symbol's, since a pointer read back from memory may reach a
neighbouring object to Alive2 and the symbol may not (6.7 rules that out only
for a round trip, finding 2).  So is
one with an exposed slot in outside memory: what a pass may do because a slot
is not reachable *yet* looks wrong there.

## Coverage (2026-12-24)

x86-64 at `-O2`; every change a pass made to a function.  A checker process has 10 s (5 s a query) on
`src/test/vir-shape`, 5 s (3 s) on the C suites (every 50th file of vcc, gcc-torture and c90), two at a time on a shared machine:
more time decides a few more.

| Corpus | Functions | Changes | Proved | Bounded | Assumed | Vacuous | Refuted | Unknown | Unsupported |
|---|---|---|---|---|---|---|---|---|---|
| vir-shape | 168 | 747 | 320 | 101 | 36 | 3 | 0 | 271 | 16 |
| C suites, sample | 224 | 882 | 385 | 36 | 64 | 2 | 0 | 359 | 36 |
| `atomic*.c` of vcc | 22 | 186 | 16 | 1 | 3 | 0 | 0 | 139 | 27 |

Proved or bounded: 56% and 48%; another 5% and 7% rest on an assumption, 45 of the C sample's 64 on slots
that share bytes.  What is unknown is nearly all Z3's time, not missing translation, so the numbers move by a
few percent with the machine's load.  Atomics are the weak spot: Z3 has to follow all of memory through each.

By pass, both corpora, passes with at least 10 changes (checked is proved + bounded + assumed):

| Pass | Changes | Checked | of them assumed | Vacuous | Unknown | Unsupported |
|---|---|---|---|---|---|---|
| `delete-loops` | 21 | 18 (86%) | 0 | 0 | 3 | 0 |
| `overwritten-stores-early` | 14 | 12 (86%) | 6 | 0 | 2 | 0 |
| `if-conversion` | 33 | 26 (79%) | 0 | 0 | 7 | 0 |
| `join-blocks` | 70 | 51 (73%) | 0 | 0 | 18 | 1 |
| `demanded-bytes` | 18 | 13 (72%) | 0 | 0 | 5 | 0 |
| `redundant-extensions` | 14 | 10 (71%) | 0 | 0 | 4 | 0 |
| `join-blocks-inlined` | 342 | 244 (71%) | 11 | 0 | 92 | 6 |
| `narrow-parameters` | 12 | 8 (67%) | 0 | 0 | 4 | 0 |
| `dead-params` | 33 | 21 (64%) | 0 | 0 | 11 | 1 |
| `promote` | 374 | 236 (63%) | 44 | 2 | 126 | 10 |
| `promote-again` | 42 | 26 (62%) | 7 | 0 | 14 | 2 |
| `simplify-again` | 29 | 16 (55%) | 0 | 0 | 12 | 1 |
| `simplify` | 272 | 143 (53%) | 21 | 2 | 119 | 8 |
| `slot-forwarding` | 57 | 27 (47%) | 6 | 0 | 25 | 5 |
| `slot-forwarding-joined` | 10 | 4 (40%) | 0 | 0 | 5 | 1 |
| `load-sink` | 18 | 7 (39%) | 0 | 0 | 11 | 0 |
| `unroll` | 10 | 3 (30%) | 0 | 0 | 6 | 1 |
| `vectorize` | 16 | 4 (25%) | 0 | 0 | 11 | 1 |
| `increment-sink` | 10 | 1 (10%) | 0 | 0 | 9 | 0 |
| `induction-offsets` | 20 | 2 (10%) | 0 | 0 | 17 | 1 |
| `x86-operators` | 17 | 0 (0%) | 0 | 0 | 17 | 0 |

## The simplifier's rules

`virtest --rules` (`src/bin/virtest/rule-units.cpp`) prints functions of a few
instructions that the rules of `simplify/rules.cpp` and `lanes.cpp` rewrite:
120 shapes, each with every choice of constant, condition, width and flag from
its pools, 49214 functions, of which the pass rewrites 33324.  They reach every
rule (line coverage, 2026-12-25; what is left are refusals and full arrays) but
those on the target's own operators (`X86`), which only the compiler has.

| Functions | Proved | Bounded | Assumed | Vacuous | Refuted | Unknown |
|---|---|---|---|---|---|---|
| 33324 | 33094 | 12 | 42 | 176 | 0 | 0 |

Assumed: a slot's or symbol's address through an integer, as it was or computed on to the
same number (finding 2 below), without that assumption refuted.  Vacuous: chains whose `nsw` and `nuw` no
argument keeps, both at once in most.  Not tried: the order of two exact quotients by 3
of `i64`, which Z3 does not finish; `eq` and `ne` of them, and all ten conditions of
`i32`, are proved.

A rule looks at its constants, so what is proved is the constants tried, not all
of them: the ends of each range and both sides of a rule's own limits.

Whether a wrong rule would be seen: 27 mistakes made in the rules one at a time
(a flag kept, a bound off by one, a guard left out).  21 were refuted, and one
made invalid VIR.  The other five change nothing a program can see: two left the
pass's output as it was, one was a guard stricter than it has to be
(`sign_extended_compare` refuses an unsigned compare with a negative constant,
which is right too), and two rewrote a value that something else still reads
(right, but no shorter); these two change the number of functions rewritten.

Tests: `simplify-rules`, in CI, runs them in the interpreter on 64 seeds.  It
fails when a shape is rewritten another number of times than it says
(`rewritten`: a rule that stopped or began to fire), or has another number of functions
that no seed compares than it says (`uncompared`: undefined before the pass on every seed; two
shapes of flags).  `virprove-rules` proves them, where `VCC_ALIVE2` is set (2 to 4 minutes),
and fails when one is unknown or unsupported, or more are vacuous or assumed than above.  A new rule
gets a shape.

## The loop passes

`virtest --loops` (`src/bin/virtest/loop-shapes.cpp`) does the same for the
passes that work on loops: 50 shapes, 3790 functions, of which 1762 are
rewritten, for the 22 passes in the table.  What made real loops run out of time
is the memory behind a pointer: two rounds that copy from one to the other are
not decided in a minute.  So these loops walk a local array of 48 bytes, filled
from the arguments, and return an element of it, which takes a tenth of a second
to a few seconds.

Each runs a constant number of rounds, or a few bits of an argument, on both
sides of the pass's own limits, and no more than `virprove-loops` unrolls
(`--unroll 10`, further where no run returns so soon).  `virtest --loops` checks
that: it counts the rounds of 88 runs of each function before and after the pass,
and fails when one has more.  So "bounded" leaves no execution of these functions
out, as far as those runs show.

| Pass | Pairs | Pass | Pairs | Pass | Pairs |
|---|---|---|---|---|---|
| `dead-params` | 6 | `induction-offsets` | 187 | `step-compare` | 140 |
| `delete-loops` | 45 | `loop-bases` | 12 | `unroll` | 680 |
| `hoist-loop-addresses` | 9 | `loop-carried-loads` | 27 | `unroll-branches` | 29 |
| `hoist-loop-constants` | 18 | `loop-entry-fold` | 39 | `unroll-counted` | 35 |
| `hoist-loop-loads` | 42 | `narrow-parameters` | 6 | `unroll-two` | 24 |
| `hoist-loop-values` | 21 | `pointer-inductions` | 24 | `vectorize` | 234 |
| `increment-sink` | 12 | `rotate-loops` | 36 | `vectorize-rest` | 12 |
| `count-down` | 124 | | | | |

None is refuted or unknown.  42 of `vectorize` rest on an assumption: 24 on
outside memory below 2^63 (accesses compared at run time), 18 on a number
staying in its object (`vector-integer-address`).  Those 18 cannot catch an
address that leaves its object by a number, the mistake of finding 2: what they
assume is that it does not.  Only `src/test/virprove/wrong/vectorize-adjacent.txt` does.

Whether a wrong pass would be seen: 20 mistakes made in ten of the passes one at
a time (a bound off by one, a guard left out, signed for unsigned).  virprove
refuted 16 and left pairs unknown for two, which fails the test as well.  The
last two only `virtest --loops` saw (a wrong compare in `unroll-counted`,
`count-down` believing a branch that says too little): the loop does not end any
more, or not within any unrolling.  Six were not seen at first, because no shape had
the case; the shapes have them now.  Three of the 20 no seed of the interpreter
showed.

Tests: `loop-rules`, in CI, runs them in the interpreter and checks the counts and the rounds;
`virprove-loops` proves them where `VCC_ALIVE2` is set (about 5 minutes).

Not covered: `tail-recursion` (a call to itself is an unknown function to
Alive2), `loop-pairs` (floats), aliasing between two pointers from outside, and
nests of loops.

## The passes' own tests

`virtest --dump src/test/vir/pass/*/*.vir`, on 2026-12-25, with the passes for Skia that main had by then: 1251
changes by 65 passes, 20 s each.  525 are proved or bounded, 67 rest on an assumption, 5 are vacuous, 612 ran out of time or
rounds, 3 are unsupported and 39 are refuted.  A cause was found for each kind, and it is no wrong pass; it is not proved for every one:

- 26 in `lane-moves`, `merge-stores`, `pair-stores` and `wide-stores`: narrow accesses side by side become one wide
  one, which is over the end of an object to Alive2 where two objects meet.  Outside memory is one piece in VIR.  The check
  that holds the pointer to its object ran out of time; with 150 s it proves two of them.  The other 24 are explained by
  this, not proved.
- 9 in `math-calls`: `fabs`, `fmin`, `sqrt` are functions like any other here, which may not return.
- 2 (`hoist-loop-loads`, `simplify`) rest on alias tags, which are not translated.
- 1 in `null-checks`: that an access near address 0 traps (SPEC-vir 6.6) is not translated.
- 1 in `slot-forwarding`: a pointer stored as a number and read back, the round trip of finding 2 through memory.

No proof at all, so only tests stand behind them: `float-pairs`, `loop-pairs`, `pair-compares`, `load-sink`, `address-sink`,
`lane-moves`.

## Found

1. **C front end: alignment claims that are false (fixed).**  Elements and
   members of an initialized local, `s.member`, the upper half of 16-byte values
   and an inlined call's result claimed the whole object's alignment.  It showed
   as vacuous proofs: the source function was undefined.  Under `-mstrict-align`
   `merge-stores` believed it and made a misaligned word store.  Test:
   `src/test/asm-shape/a64-initializer-strict-align.c`.
2. **The simplifier did what 6.7 forbade (decided: 6.7 allows it).**
   `rules.cpp` replaces `i2p(p2i(p))` by `p`.  For a pointer already based on the
   exposed set (6.3) the two are the same.  For the address of a slot or symbol
   `p` may only reach that object, where 6.7 let `i2p`'s result reach any exposed
   one, and Alive2 refuted the change.  LLVM 23 makes the same change for a
   parameter, a global and a stack slot (`opt -passes=instcombine`;
   `-disable-i2p-p2i-opt` turns it off for a slot), also through `(p + n) - n` and an exact
   quotient times its divisor, and leaves `i2p(p2i(p) + n)` alone.  6.7 now says the same: a program that reaches another object
   through the round trip is undefined.  virprove takes it so, and says it
   with the proof, where the pass left no round trip.  Where it left some, the
   others are still pointers to anything exposed, and a counterexample is unknown.

   Checking 6.7 against what makes pointers found two miscompiles (jdahlin/vroom#1637,
   doc/CODEGEN-miscompiles.md): the vectorizer made `i2p(p2i(@a) + 4k)` the sum
   `ptradd(i2p(p2i(@a)), 4k)`, which `simplify-factored` then folded to `ptradd(@a, 4k)`, so a
   load of the neighbouring object left the loop; and C's builder made `(long)a + d` a
   `ptradd`.  Neither came from a proof, but the first is refuted now
   (`src/test/virprove/wrong/vectorize-adjacent.txt`: the loop runs from one slot into the one behind it), and with the
   fix it is not (`right/`).  virprove had let a round trip that only the pass's output has reach anything; it is
   the pointer it began with there too.

Not found: the lost width in `hoist-loop-addresses`
(`src/test/vir-equiv/lost-width.txt`), which `virtest --equiv` reports.  Z3 gives
up at every bound tried (1, 2 and 4 rounds, up to 250 s).

## Steps

| Step | What | Status |
|---|---|---|
| A0 | The adaptor, `virprove`, the coverage above | done (2026-12-24) |
| A1 | Decide 6.7 against `i2p(p2i(p))` | done (2026-12-25): the round trip is the pointer it began with, as in LLVM |
| A2 | The loop passes: most of the time limits.  Smaller functions written for the purpose, one per pass, rather than a longer limit | done (2026-12-25): 22 passes, none refuted; not `tail-recursion`, nests, or two pointers from outside |
| A3 | String literals and data items from the unit, x86 operations with a simple meaning (`pshufd`, `blend`) as vector operations | set aside (2026-12-25) for A7 |
| A4 | Generated units for each rule of the simplifier, as Alive2 is used on InstCombine | done (2026-12-25): no rule refuted; for the constants tried, not for all |
| A5 | A `vtest` suite, run where `virprove` was built: wrong changes never proved, right ones proved | done (2026-12-24) |
| A6 | Whether a plain load may take an older value across an `aload` | done (2026-12-24): no, as in LLVM; SPEC-vir 10.3 says so, and the passes already asked for it |
| A7 | Random functions with branches, loops, vectors and memory, run in the interpreter before and after every pass (`vtest vir-random`): what the proofs time out on | done (2026-12-25): found two miscompiles (doc/CODEGEN-miscompiles.md: 16-bit elements, lanes of zeros shifted) and `i16x8` parameters that the verifier refused; what is not generated: PLAN-robustness.md |
