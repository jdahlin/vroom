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
```

Off by default: nothing of vcc links it, and CI does not build it.  Exit status 1
when a change is refuted.

## Verdicts

| Verdict | What it says |
|---|---|
| proved | The function after the pass refines the one before it |
| bounded | The same for executions within the unrolled loops (4 rounds; doubled up to 64 while no execution returns) |
| assumed | Proved, if no pointer is read where part of one was overwritten by a narrower store |
| vacuous | The source function is undefined for every input: nothing was checked |
| refuted | A counterexample, printed |
| unknown | Out of time, a counterexample that rests on an operation left opaque, or on a number the model chooses (below) |
| unsupported | The translation does not cover the function |

What even "proved" does not say:

- Termination: Alive2 checks partial correctness.  A pass that makes a loop
  endless, or deletes an endless one, is not caught.
- Alias tags are not translated, so a pass that uses them has no proof to
  find: its change is unknown or refuted, never wrongly proved.
- The translation itself (`src/bin/virprove/translate.cpp`) and Alive2 are trusted.
- The builder, the register allocator and the lowerings are not covered.

## VIR in Alive2's terms

VIR has no undef or poison (SPEC-vir.md R1), Alive2's IR has both.

| VIR | Translation |
|---|---|
| `nsw`, `nuw`, `exact`, `nz` | LLVM's flag, then an assumption that the result is well defined: VIR's UB is immediate |
| Shift count | Masked, as 7.x defines it; `INT_MIN / -1` is defined |
| Load | Each byte frozen, so an unwritten byte is one value (6.1); whole words when every access has one width |
| Pointers (6.3-6.7) | A parameter, a call's result and `i2p` are raw addresses into any exposed object; `slotaddr` and `symaddr` point into theirs |
| A pointer in memory | Its address, when either function has an `i2p` or mixes pointer and word accesses |
| Alignment flag | A promise: a misaligned access is undefined |
| Volatile, atomic, `barrier` | Calls that both functions make in the same order with the same arguments |
| `memcpy`, `memmove`, `memset`, `memcmp`, `strlen` calls | What they do |
| Other calls | Unknown functions of their arguments and the exposed memory |
| x86 and crc operations | Opaque pure functions: a proof holds, a counterexample is reported as unknown |
| `switch` | Range tests |
| Exceptions, `fenv`, variadic functions, `alloca`'s stack restore | Unsupported |

A slot's address has another number in each of the two functions.  Call
arguments are compared by the slot they point into; an address stored in memory
cannot be, so a counterexample in such a pair is reported as unknown.

## Coverage (2026-12-24)

x86-64 at `-O2`; every change a pass made to a function.  A checker process has 10 s (5 s a query) on
`src/test/vir-shape`, 5 s (3 s) on the C suites (every 50th file of vcc, gcc-torture and c90), two at a time on a shared machine:
more time decides a few more.

| Corpus | Functions | Changes | Proved | Bounded | Assumed | Vacuous | Refuted | Unknown | Unsupported |
|---|---|---|---|---|---|---|---|---|---|
| vir-shape | 168 | 728 | 335 | 108 | 12 | 4 | 0 | 257 | 12 |
| C suites, sample | 224 | 857 | 427 | 47 | 9 | 2 | 0 | 337 | 35 |

Checked (proved, bounded or assumed): 62% and 56%.  The four vacuous changes of vir-shape and the two of
the C suites were not counted.  What is unknown is nearly all Z3's time, not missing translation.

By pass, both corpora, passes with at least 10 changes (checked is proved + bounded + assumed):

| Pass | Changes | Checked | Unknown | Unsupported |
|---|---|---|---|---|
| `delete-loops` | 21 | 18 (86%) | 3 | 0 |
| `overwritten-stores-early` | 13 | 11 (85%) | 2 | 0 |
| `if-conversion` | 34 | 27 (79%) | 7 | 0 |
| `redundant-extensions` | 13 | 10 (77%) | 3 | 0 |
| `simplify-unrolled` | 13 | 10 (77%) | 3 | 0 |
| `join-blocks` | 72 | 53 (74%) | 18 | 1 |
| `join-blocks-inlined` | 342 | 244 (71%) | 92 | 6 |
| `narrow-parameters` | 12 | 8 (67%) | 4 | 0 |
| `promote-again` | 42 | 27 (64%) | 13 | 2 |
| `dead-params` | 33 | 21 (64%) | 11 | 1 |
| `promote` | 374 | 233 (62%) | 129 | 10 |
| `simplify-again` | 29 | 17 (59%) | 11 | 1 |
| `simplify` | 271 | 147 (54%) | 113 | 8 |
| `slot-forwarding-joined` | 10 | 5 (50%) | 4 | 1 |
| `slot-forwarding` | 56 | 27 (48%) | 24 | 5 |
| `vectorize` | 15 | 3 (20%) | 11 | 1 |
| `induction-offsets` | 20 | 3 (15%) | 16 | 1 |
| `increment-sink` | 10 | 1 (10%) | 9 | 0 |
| `x86-operators` | 18 | 0 (0%) | 18 | 0 |

## Found

1. **C front end: alignment claims that are false (fixed).**  Elements and
   members of an initialized local, `s.member`, the upper half of 16-byte values
   and an inlined call's result claimed the whole object's alignment.  It showed
   as vacuous proofs: the source function was undefined.  Under `-mstrict-align`
   `merge-stores` believed it and made a misaligned word store.  Test:
   `src/test/asm-shape/a64-initializer-strict-align.c`.
2. **The simplifier does what 6.7 forbids (open, a decision).**
   `rules.cpp` replaces `i2p(p2i(p))` by `p`.  For a pointer already based on the
   exposed set (6.3) the two are the same.  For a slot's address they are not:
   the result may only reach that slot, where `i2p`'s could reach any exposed
   object.  No C program with defined behaviour is known to notice.  Either the
   rule asks that `p` is not based on a slot, or 6.7 allows it.

Not found: the lost width in `hoist-loop-addresses`
(`src/test/vir-equiv/lost-width.txt`), which `virtest --equiv` reports.  Z3 gives
up at every bound tried (1, 2 and 4 rounds, up to 250 s).

## Steps

| Step | What | Status |
|---|---|---|
| A0 | The adaptor, `virprove`, the coverage above | done (2026-12-24) |
| A1 | Decide 6.7 against `i2p(p2i(p))` | open |
| A2 | The loop passes: most of the time limits.  Smaller functions written for the purpose, one per pass, rather than a longer limit | open |
| A3 | String literals and data items from the unit, x86 operations with a simple meaning (`pshufd`, `blend`) as vector operations | open |
| A4 | Generated single-instruction units for each rule in `simplify/rules.cpp`, as Alive2 is used on InstCombine: the only way here to cover a rule for all constants | open |
| A5 | A `vtest` suite over the proved units, run where `virprove` was built | open |
