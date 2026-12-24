# Miscompiles: what went wrong, and what structure would have prevented it

A log of the programs vcc compiled to the wrong code without saying so: one entry per
bug, newest first.  It is the evidence for redesigning the code generator: a fix closes
one bug, the entries together show which structure keeps making them.  The bug classes
(A-F) and the rules for new code are [PLAN-invariants.md](PLAN-invariants.md)'s.

The log starts 2026-12-24.  It is not a history: of the earlier miscompiles only those
that a document here already describes are included.

## Keeping it updated

Every fix of a miscompile adds an entry here, in the pull request that has the fix.

- **What counts**: accepted source, wrong behaviour at run time (a wrong value, a crash,
  a wrong layout or symbol).  Not an internal error, a refusal, or slow code.
- **A test comes with it**, one that fails without the fix: run it against a compiler
  that does not have the fix, and say so in the entry.
- **Root cause, not the line changed**: which assumption was false, and where it was made.
- **Why nothing caught it** names the suites and checks that ran on such code and passed.
- **Structure** says what design would make the bug impossible or loud.  Write "none
  known" rather than something vague.
- When a structure is built, mark its row in "What the entries ask for" with the commit;
  do not delete the entry.

Template:

```
### YYYY-MM-DD Title: the wrong behaviour in a few words
- **Symptom**: what was seen, where, at which levels and targets.
- **Reduced**: the smallest source.
- **Root cause**:
- **Why nothing caught it**:
- **Fix and test**: commit, test file.
- **Class**: A-F (PLAN-invariants.md), or a new one.
- **Structure**: what would have prevented it.
```

## What the entries ask for

| Structure | Entries | Status |
|---|---|---|
| Data without an initializer is an explicit state: a referenced static whose definition was never lowered is an internal error, never zeros | 2026-12-24 | open |
| A function's body and what belongs to it (static locals, guards) are lowered as one unit, whether it is emitted, inlined or both | 2026-12-24 | open |
| Random programs of the shape a pass edits, run in VIR's interpreter before and after it | 2026-12-24 (lost store, splat's lane) | slots: `vtest vir-slots`; other shapes open |
| A multi-result instruction's outputs are live from the instruction, in the liveness model | 2026-12-15 | see PLAN-invariants.md |
| A checker that does not share the checked code's view | 2026-12-15 | see PLAN-invariants.md |

## Entries

### 2026-12-24 A lane of a splat becomes a lane of another vector
- **Symptom**: none in a project; the first full run of `vtest vir-slots`, before it reached main.
- **Reduced**: `r = {b, b}; r[0] = a[0];` gave `a`, so `r[1]` was `a[1]`.
- **Root cause**: `rebuilt_vector` (`vir/pass/simplify/lanes.cpp`) finds the vector whose lanes are
  put back in their places.  One variable meant both "the vector that has the lanes not inserted"
  and "the vector found so far".  When lane 0 came from `a`, lane 1, which was the splat's, was
  taken for one `a` already had.
- **Why nothing caught it**: the fixtures of the rule had splats whose lanes all come from one
  vector, or an insert in the first lane checked.  No function of the suites has the pattern.
- **Fix and test**: the commit that adds this entry;
  `vir/pass/simplify/keep-never-splat-lane-of-another.vir` and `vtest vir-slots --full`, which
  found it (unit 17), fail without the fix.  No C++ program is known to reach it:
  `cxx/run/splat-lane.cpp` has the source forms and passed before as well.
- **Class**: A (a fact the loop relied on, that the base was no splat, was not recorded).
- **Structure**: random programs per pass (`vir-slots`); none known for the rule itself.

### 2026-12-24 A store is lost when two objects are filled in turn
- **Symptom**: none in a project; found while extending the pass, before it reached main.
  x86-64 at `-O1` and up; arm64's code for the program below is the same with and without the fix.
- **Reduced**:
  ```
  struct Pair { double low, high; } x, y;
  x.low = a; y.low = b; x.high = b; y.high = a;   // then both read as vectors, in another block
  ```
- **Root cause**: `slot-lanes` joins the two halves of 16 bytes that are stored one after the
  other.  It remembered one open half per block, while its search for the other half skipped
  stores to other objects.  The first half of `y` replaced that of `x`, whose own store
  had already been left out.
- **Why nothing caught it**: the fixtures filled one object at a time.  vir-equiv compares
  every pass on the C and C++ suites' functions, and none of them fills two objects in turn.
- **Fix and test**: the commit that adds this entry; `cxx/run/slot-lanes-interleaved.cpp`
  (fails at `-O1` and `-O2` without the fix), `vir/pass/promote/change-lanes-interleaved*.vir`,
  `change-lanes-nested.vir`.
- **Class**: B (which stores form a group was decided twice, by the search and by the rewrite).
- **Structure**: one description of a group (`Filling`), made by the search and used by the
  rewrite; and random slot programs (`vtest vir-slots`), which find the old bug.
  Since then the pass is gone: `promote` makes such a vector an SSA value, whose lanes need no
  search for the other half.

### 2026-12-24 Every index of a shuffle is 0 when it is a function's value
- **Symptom**: none in a project; a new test of all shuffle sizes failed 7518 lanes at
  every level, and on main as well.
- **Reduced**:
  ```
  template <int I> constexpr int id() { return I; }
  __builtin_shufflevector(x, x, id<3>(), id<2>(), id<1>(), id<0>())   // {x[0], x[0], x[0], x[0]}
  ```
- **Root cause**: the analysis evaluated each index and checked its range, then handed on the
  expression's node.  Code generation read `node.value`, which only a literal's node has; a
  call's says 0, a valid index.
- **Why nothing caught it**: the tests had literals and plain packs (`I...`), whose nodes are
  literals.  A node without a value reads as the value 0, so nothing could tell.
- **Fix and test**: the list holds literals of the values that were checked;
  `cxx/run/vector-shuffle-sizes.cpp` (without the fix: 7518 failures).  sema2 did not have it.
- **Class**: A (whether a node has a value is recorded nowhere).
- **Structure**: a node's constant is read through an accessor that knows which kinds have one.

### 2026-12-24 Static tables of a function that is only inlined are zeros
- **Symptom**: 58 of 485 Skia benchmarks drew different pixels from clang's, the same ones
  at `-O0`, `-O1` and `-O2`: gradients, morphology filters, shadows, Perlin noise.  Every
  pixel of a vector got the same position.
- **Reduced**:
  ```
  __attribute__((always_inline)) static inline const float *k()
  { static constexpr float t[] = {0.5f, 1.5f}; return t; }
  const float *f() { return k(); }      // t: .zero 8
  ```
- **Root cause**: the direct builder puts an `always_inline` body in place of its call
  (`Emitter::inline_call`), but the function's static locals are defined by another path,
  the lowering of the function itself (`define_static_locals`).  A function with internal
  linkage is lowered only when its symbol is used, and inlining did not count as a use.
  The inlined code then named a symbol that nobody had given an initializer.
- **Why nothing caught it**: no test had a static local in an internal `always_inline`
  function without an out-of-line use.  The object looked right: the symbol was there,
  with the right size, so symbol comparisons passed.  Data emission cannot tell "zero
  initialized" from "never defined" and writes `.zero` for both.  Skia's differing hashes
  were known before they were explained.
- **Fix and test**: b9f6f1b81c, `cxx/run/always-inline-static-local.cpp` (without the fix:
  zeros, a null pointer, a counter that starts at 0).  sema2's lowering did not have it.
- **Class**: A (whether a static has been defined is recorded nowhere) and B (two paths
  lower a function's body, one of them only part of it).
- **Structure**: the first two rows of the table.  Either is enough: the first makes the
  bug loud, the second impossible.

### 2026-12-15 An inline asm output overwritten before it is read (liblzma)
- **Symptom**: liblzma's decoder crashed at `-O1` and up.
- **Reduced**: not kept here; an inline asm with 8 outputs under register pressure.
- **Root cause**: the outputs of a multi-result instruction sit in fixed registers until
  their projections, which the liveness model did not record.  The allocator moved the
  first projection into `rbx`, which still held a later output.
- **Why nothing caught it**: the verifier and `-fvir-check` were on and silent: the
  allocation checker shared the allocator's view.
- **Fix and test**: ae7b7f245; PLAN-invariants.md, "The trigger", has the account.
- **Class**: A and C.
- **Structure**: PLAN-invariants.md rules 1 and 3.
