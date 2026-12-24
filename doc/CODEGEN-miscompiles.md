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
| Random programs of the shape a pass edits, run in VIR's interpreter before and after it | 2026-12-24 (lost store, splat's lane, store behind a load) | slots: `vtest vir-slots`, with loops and late writes; other shapes open |
| A pass asks what a block holds of a record that editing does not empty | 2026-12-24 (store behind a load) | open |
| The interpreter runs the target's operations, so that `vir-equiv` covers the target's own rows | 2026-12-24 (masks of a blend) | open |
| A multi-result instruction's outputs are live from the instruction, in the liveness model | 2026-12-15 | see PLAN-invariants.md |
| A checker that does not share the checked code's view | 2026-12-15 | see PLAN-invariants.md |

## Entries

### 2026-12-24 Rust: a constant is evaluated as a type nobody gave it
- **Symptom**: none in a project; Rust only, found by a review before it reached main.
- **Reduced**: `u64::MAX > 5` was false, `!(5 > 3) as i32` was -2; and `const X: i32 = i32::MAX + 1`
  wrapped from `-O1` on, where rustc refuses it.
- **Root cause**: `constant.cpp` guessed the type of an operand from its syntax, with `i32` for what it
  did not know, although the checker had recorded the type.  Overflow in a constant was left to the
  code that uses it, which checks only at `-O0`.
- **Why nothing caught it**: the programs of `rust-run` had no comparison of a number wider than `i32` with a literal.
- **Fix and test**: `rust/run/semantics.rs`, `rust/fail/constant-overflow.rs`; both fail without the fixes.
- **Class**: B (the type of an expression was decided twice).
- **Structure**: an expression has one type, read through one function; a guess is an error.

### 2026-12-24 Rust: a method is found by what the instance's type has
- **Symptom**: none in a project; Rust only, found by a review before it reached main.
- **Reduced**: with a function `name` of its own on the type `Own`, `fn one<T: One>(x: T) { x.name() }`
  called that one for `one(Own)`, not `One`'s; of two traits' methods of one name the last was taken.
- **Root cause**: a generic body is checked once for each instance, with `T` replaced by its type, so
  that a method written on a `T` could not be told from one on the type.
- **Why nothing caught it**: no test had two functions of one name for a type.
- **Fix and test**: `rust/run/bounds.rs`, `rust/fail/ambiguous.rs`; both fail without the fixes.
- **Class**: A (what the source said of a type was not recorded).
- **Structure**: while an instance is checked, `T` is a type of its own that knows its bounds
  (it was not yet: see the next entry).

### 2026-12-24 Rust: a generic body still sees what `T` stands for
- **Symptom**: none in a project; Rust only, found by a review before it reached main.
- **Reduced**: with `trait A { fn name(&self) -> i32; }` and `trait B { fn name(self) -> i32; }`,
  `fn f<T: A>(x: T) -> i32 { same(&x).name() }` called `B`'s for a `T` that has both.  So did
  `(&mut *x).name()` and a method on a struct's field of type `&T`.
- **Root cause**: the fix of the entry above made `T` a variable already found to be the instance's
  type.  Whatever looked through variables, unification first of all, lost that it was a `T`.
- **Why nothing caught it**: the test for that entry called the method on a parameter itself, never on
  what a call or a field gave back.  A body that uses more than its bounds was accepted without a word.
- **Fix and test**: `rust/run/parameters.rs`, `rust/fail/parameter-uses.rs`; both fail without the fix.
- **Class**: A (a fact about a type kept where one careless read loses it).
- **Structure**: `T` is a kind of type, equal to itself only (`Type::Kind::Parameter`); nothing can read
  through it, and `TypeTable::erase` is the one way to the instance's type.

### 2026-12-24 Rust: the wrong constant, impl or operator, without a word
- **Symptom**: none in a project; Rust only, found by a review before it reached main.
- **Reduced**: `trait Bits { const BITS: u32; const MASK: u64 = (1u64 << Self::BITS) - 1; }` with
  `impl Bits for u8 { const BITS: u32 = 4; }` gave a `MASK` of 255, from `u8::BITS`.  `a != b` called
  `eq` where the type has its own `ne`.  `[0u8; A::N]` took one of two impls that have an `N`, and of
  two impls for one type the later one was used.  `&S<[u32]>` was a thin pointer.
- **Root cause**: the constant evaluator read a trait's body with the instance's types, which the
  checker had stopped doing.  `!=` was lowered as `!(a == b)`.  `implementation_of` took any match for
  the only one, and nothing looked for impls that overlap.  `is_unsized` did not look at a struct's
  last field.
- **Why nothing caught it**: each test had one constant, impl or method that could be meant.
- **Fix and test**: `rust/run/trait-selection.rs`, `rust/fail/trait-choice.rs`, `trait-coherence.rs`,
  `unsized.rs`.
- **Class**: B (a second path, the evaluator's, that decides what a name means) and A.
- **Structure**: constants are evaluated with the parameters the checker uses
  (`Program::with_parameters`), and an impl is used only when it is the one match.

### 2026-12-24 Rust: `ref` on a `str` or a slice has no length
- **Symptom**: none in a project; Rust only, found by a review before it reached main.
- **Reduced**: `fn a(s: &str) -> usize { let ref r = *s; r.len() }` gave 0, or what the slot held.
- **Root cause**: a pattern is matched against an address alone, and `bind` stored that one word in the
  two-word slot of `r`.
- **Why nothing caught it**: every `ref` in the tests was to a value with a size.
- **Fix and test**: the address of an unsized value in a pattern is that of a reference to it
  (`FunctionLowering::matched_at`), which `bind` copies whole; `rust/run/patterns.rs`.
- **Class**: A (the length is dropped on the way, and the store cannot tell).
- **Structure**: patterns could be given a `Reached`, as places are, in place of a bare `Value`.

### 2026-12-24 Rust: a macro takes the rule for a literal
- **Symptom**: none in a project; Rust only, found by a review before it reached main.
- **Reduced**: `outer!(1 + 2)`, whose `$e:expr` is given on to a macro with the rules `($l:literal)`,
  then `($e:expr)`, took the first.
- **Root cause**: a fragment that a macro gives on is one token.  Whether a rule's fragment can begin
  with it was decided without looking at what kind of fragment it is.
- **Why nothing caught it**: the tests gave fragments on only to macros with one rule.
- **Fix and test**: `rust/run/macro-groups.rs` fails without the fix.
- **Class**: new: a rule of the language that was not known.
- **Structure**: none known.

### 2026-12-24 Rust: a guard sees only the first alternative that matches
- **Symptom**: none in a project; Rust only, found by a review before it reached main.
- **Reduced**: `match (1, 2) { (x, _) | (_, x) if x == 2 => x, _ => 99 }` gave 99, not 2.
- **Root cause**: an or-pattern was lowered to one label that all alternatives go to, with the guard
  behind it, so nothing could go back to the next alternative.
- **Why nothing caught it**: the tests had guards and or-patterns, but not both in one arm.
- **Fix and test**: `rust/run/semantics.rs` (`guards`) fails without the fix.
- **Class**: new: a rule of the language that was not known.
- **Structure**: none known.

### 2026-12-24 Rust: enums are not laid out as C and Rust promise
- **Symptom**: none in a project; Rust only, found by a review before it reached main.
- **Reduced**: a `repr(C)` enum was 1 byte, not an `int`; `Option<&T>` was 16 bytes, also as an
  `extern "C"` function's parameter or result, where C has a pointer.
- **Root cause**: `repr(C)` was accepted and ignored; the layout without a tag that core documents for
  `Option<&T>` was left out, and nothing refused it where it is seen from outside.
- **Why nothing caught it**: layouts were compared only within the program itself.
- **Fix and test**: `rust/run/semantics.rs` (`representation`, `pointers`: a call of `strchr`) fails without the fix.
- **Class**: new: an attribute accepted without an effect.
- **Structure**: what is parsed and has no effect is refused.

### 2026-12-24 Rust: constants that point to nothing, and numbers that became addresses
- **Symptom**: a `const` of type `&[u32]` whose elements a `const fn` computes printed
  garbage.  `N(1 << 60)` of an enum that also has a `&str` variant became an address.
- **Reduced**:
  ```
  const fn f(n: u32) -> u32 { n * 2 }
  const Q: &[u32] = &[f(21), f(4)];
  fn g() -> &'static [u32] { Q }        // the address of g's own frame
  ```
- **Root cause**: a constant was run to find its errors, but its uses lowered its expression
  again, in their own frame.  And the interpreter told a result's addresses from its numbers
  by their value, at the offsets of the pointers of every variant.
- **Why nothing caught it**: the tests read such constants in the function that named them,
  while the frame was there, and no test had a number as large as the interpreter's addresses.
- **Fix and test**: the run's result is the constant's data; the front end walks it by its
  type and the enum's tag, and makes data of what it points to.
  `rust/run/constants-with-references.rs`, `constants-of-constants.rs`.
- **Class**: B (two ways to a constant's value) and A (an address was told by its value).
- **Structure**: a constant has one value, `CrateLowering::constant_symbol`'s.

### 2026-12-24 Rust: two associated types of one name are one in a trait object
- **Symptom**: `d.c()` below printed a random number, rustc `str`.
- **Reduced**:
  ```
  trait B { type T; fn b(&self) -> Self::T; }  trait C { type T; fn c(&self) -> Self::T; }
  trait A: B<T = u8> + C<T = &'static str> {}      // d: &dyn A
  ```
- **Root cause**: the types that `dyn A` names were kept and found by their name alone, so the
  second `T` was lost and `C::T` was `u8`.  The coercion to `&dyn A` compared that list only.
  In a bound, `X: F<T = char>` said what `C::T` is too, where `F: C` has a `T` of its own.
- **Why nothing caught it**: caller and callee disagree on the result's type through a table,
  which has no types.  The tests had one associated type per object.
- **Fix and test**: a type is known by its trait and name (`Program::object_types`,
  `type_owner`); `run/trait-object-types.rs`.
- **Class**: A (a key that leaves out what tells two things apart).
- **Structure**: none.

### 2026-12-24 Rust: an argument is coerced to a type that is not known yet
- **Symptom**: `{:>5.3}` of a `str` through core's `Formatter::pad` crashed at `-O0`.
- **Reduced**: `s.get(..i).unwrap_or(&s)`, `s: &str`: a `&&str` was read as a `&str`.
- **Root cause**: the parameter's type was `<RangeTo as SliceIndex>::Output`, still an unknown
  when the argument was checked, so it became `&&str`.  When the associated type was found to
  be `str`, the result of `unify` was dropped.
- **Why nothing caught it**: a contradiction between types that nobody reports is not seen by
  a later stage: the lowering takes each expression's own type.
- **Fix and test**: open associated types are settled before a coercion, and one that differs
  from what was taken for it is E0308; `run/associated-coercions.rs`.
- **Class**: A (a failed `unify` was not recorded anywhere).
- **Structure**: `TypeTable::unify` is `[[nodiscard]]`; the five places that drop its
  result do so in so many words.

### 2026-12-24 Rust: a closure panics on overflow in a release build
- **Symptom**: `let c = |x: u8| x + 1;` panics at `-O1` and up, where a function wraps.
- **Root cause**: "is it a constant's" was asked as "has it no function", and a closure has none.
- **Why nothing caught it**: the overflow test runs at `-O0` only.
- **Fix and test**: the question goes to the function around the closure; `run/overflow-wraps.rs`.
- **Class**: A (absence of one thing read as presence of another).
- **Structure**: none.

### 2026-12-24 Rust: a reference to a part of a constant points into a dead frame
- **Symptom**: `mk().r` printed 23145 at `-O0`, 7 with rustc; right by chance from `-O1`.
- **Reduced**:
  ```
  struct C { a: u32 }  const K: C = C { a: 7 };  struct H { r: &'static u32 }
  fn mk() -> H { H { r: &K.a } }          // also &T[i], &K.b[i..j], &[1, 2, 3][1..], K.b.iter()
  ```
- **Root cause**: `&K` was the constant's address, but a field or an element was "a place", and
  a place that starts with a value starts with a copy of it on the stack.  `&size_of::<u32>()`
  and `&(f as fn(u32) -> u32)` were not on the list of what lives as long as the program.
  Of a `static mut` of zeros the evaluator took the size to be 0, so an address 2^28 bytes
  into it became one in another object.
- **Why nothing caught it**: the first fix and its tests had whole constants only.  The frame's
  bytes are often still there when they are read.
- **Fix and test**: a shared borrow looks for the innermost value of its place, and starts from
  that one's data (`FunctionLowering::reach_shared`); `run/references-to-parts.rs` (a call that
  overwrites the frame comes before each use), `fail/static-too-large.rs`.
- **Class**: B (a whole constant and a part of one took two paths).
- **Structure**: one function decides where a borrowed value lives.

### 2026-12-24 Rust: destructors that never ran
- **Symptom**: with `--sysroot`, `impl Drop` compiled without a word and `drop` was never
  called.  Core's `sort_unstable`, whose `CopyOnDrop` puts the last element back in its
  destructor, lost elements; `ptr::drop_in_place` called itself until the stack ran out.
- **Reduced**:
  ```
  struct D; impl Drop for D { fn drop(&mut self) { println!("d"); } }
  fn main() { let _d = D; }             // printed nothing
  ```
- **Root cause**: the stand-in library has no `Drop`, so the plan listed it as refused.
  Core's own `drop.rs` defines the trait, and nothing told the compiler that it means more
  than any other.  `drop_in_place`'s own body only calls itself; rustc replaces it.
- **Why nothing caught it**: the refusal was a missing name, not a check, and was tried
  without `--sysroot` only.
- **Fix and test**: variables that never move are dropped, any other value with a destructor
  is an error; `rust/run/destructors.rs`, `core-slices.rs`, `core-drop-in-place.rs`,
  `rust/fail/unsupported-moves.rs`.  A review then found ways past that error: `&D(1)`,
  which became static data, a method's `self` by value, and bindings of patterns
  (`rust/fail/unsupported-borrows.rs`).
- **Class**: A (nothing recorded that the trait has a meaning the compiler does not give it).
- **Structure**: a `#[lang]` item of core that the compiler does not know is refused where it
  is used; not done yet.

### 2026-12-24 Rust: closures that call closures, and `ref mut` through `Deref`
- **Symptom**: none in a project; Rust only, found by a review before it reached main.
- **Reduced**: `let f = move || consume(s); || f()` as a function's result read a dead
  frame; `FnOnce() + Copy` called twice on `move || { n += 1; n }` gave 12 for 11;
  `let A { ref mut x } = *d` called `deref`, not `deref_mut`.
- **Root cause**: a closure's captures were found before those of the closure it calls,
  whose empty list then read as "`Copy`, `Fn`", so it was captured by reference.  A call
  through `FnOnce` passed the original's address, not a copy's.  Patterns never asked
  that the place they borrow from is mutable, which also picks `deref_mut`.
- **Why nothing caught it**: each test's closures captured plain variables, and each
  `ref mut` was of a `mut` local.
- **Fix and test**: `rust/run/closures-in-closures.rs`, `patterns-by-reference.rs` and the
  `rust/fail` tests of the same names fail without the fixes.  What another closure
  captures is now found when the walk meets a value of its type.
- **Class**: A (an empty list of captures and one not found yet looked the same).
- **Structure**: `ClosureType::has_captures` says which; a reader that has to ask is not done.

### 2026-12-24 Rust: an error, an order and an end that are dropped
- **Symptom**: none in a project; Rust only, found by a review before it reached main.
- **Reduced**: `write!(f, "{}", x)?` went on when `x`'s `fmt` returned `Err`; `S { a: f(), ..g() }` called
  `g` first; `&a[0..=usize::MAX]` was an empty slice, not a panic.
- **Root cause**: the result of `fmt` was not looked at; the base was made in place and then written over;
  the inclusive end was made exclusive by an addition that wraps.
- **Why nothing caught it**: no test had a failing `fmt`, a base with a side effect, or the greatest index.
- **Fix and test**: `rust/run/semantics.rs`, `panic-format.rs` and `panic-inclusive.rs` fail without the fixes.
- **Class**: new: three rules of the language that were not known.
- **Structure**: none known.

### 2026-12-24 A store behind a load is not seen in a loop
- **Symptom**: none in a project; found by a review of the pass, before it reached main.
- **Reduced**: a loop whose block reads all 16 bytes of an object, then writes the upper 8,
  and has another load that `pair-loads` replaces: from the second round the upper half read
  is the lower half (or 0, for the padding of an integer).
- **Root cause**: `pair-loads` asks whether anything in the function writes the bytes no store
  before the load has written.  It asked `f->blocks`, but `Editor::block_restart` empties the
  record of the block that is being written again, so the stores behind the load were not in it.
- **Why nothing caught it**: no fixture of the pass had a loop, nor did the random functions of
  `vtest vir-slots`; and the pass is right when the load is the only one it finds in its block.
  The checker would have excused it too: `virtest --equiv` runs a function that reads bytes nothing
  wrote again with other such bytes, to see whether they reach its log, and changed the memory
  behind its pointers along with them, so every such function was "unwritten before".
- **Fix and test**: the commit that adds this entry;
  `vir/pass/pair-loads/change-loop-high-written-behind.vir` and
  `change-loop-padding-written-behind.vir` fail without the fix.
- **Class**: A (that a block's record is not valid while it is edited is written nowhere).
  `vtest vir-slots`, whose loops now read a slot before its last bytes are written, finds it in 8
  of 44 cases without the fix; `equiv-dump-unwritten-unused` holds the checker to it.
- **Structure**: decide on the function as it was, edit after.

### 2026-12-24 A masked builtin does not evaluate the source its mask replaces
- **Symptom**: none in a project; found by two reviews, before it reached main.  x86-64, C and C++,
  every level.
- **Reduced**: `_mm512_mask_roundscale_ps(g(x), 0xffff, x, 9)` did not call `g`; the same for the
  extracts of an upper half, `vcvtps2ph`, `vrcp14ps` and, found first, the gathers.
- **Root cause**: a builtin that is one instruction evaluates the instruction's operands.  With a
  mask of all ones the source is not one of them.  Each of the three front ends had its own loop.
- **Why nothing caught it**: the intrinsics' tests pass values.  The first fix was of the gathers
  only, where the review had found it, and did not ask which other builtins drop an argument.
- **Fix and test**: the commit that adds this entry; `cxx/run/masked-blend-narrowed.cpp` and
  `vcc/avx512-masked-source.c` fail without it.
- **Class**: B.
- **Structure**: `X86Operator::drops` says which arguments an operator does not read, once, and
  every lowering evaluates those.

### 2026-12-24 A blend by a mask that has lost lanes chooses by all of them
- **Symptom**: none in a project; found by a review, before it reached main.  x86-64 with
  AVX-512, `-O1` and up.
- **Reduced**: `_mm512_mask_blend_epi32((__mmask8)_mm512_test_epi32_mask(c, c), x, y)`, `c` a
  compare of lanes: lanes 8 to 15 came from `y` too.  Also with `(c & 1) & 2`, which is 0, as
  the vector tested.
- **Root cause**: `blend_by_lanes` (`arch/x64/vir/operators.cpp`) goes from the mask back to the
  compare it was made of.  It took every `ext` for a widening, but `ext.1u` also cuts to 8 bits;
  and `lanes_set` checked each constant and'ed to the lanes alone, not what all of them leave.
- **Why nothing caught it**: the run test had masks of all 16 lanes.  VIR's interpreter does not
  run the target's operations, so `vir-equiv` skips these functions.
- **Fix and test**: the commit that adds this entry; `cxx/run/masked-blend-narrowed.cpp` fails
  without it.
- **Class**: B (what bits a value can have is known to known-bits, and decided again here).
- **Structure**: the second new row of the table.

### 2026-12-24 A gather reads lanes its mask leaves out, or drops a call
- **Symptom**: none in a project; found by a review.  The C part was on main before.
- **Reduced**: `__builtin_ia32_gatherd_d256(src, p, at, f(-1), 4)` loaded every lane whatever `f`
  returned; so did a mask variable that was all ones first and assigned later.  And
  `_mm512_mask_i32gather_epi32(g(), 0xffff, at, p, 4)` never called `g`, in C and in C++.
- **Root cause**: the C walker takes the mask for all ones by the shape of its expression, a call
  with one argument of -1, without looking at which function is called or at later writes.  The
  operand that gives no lane was left out as if to evaluate it did nothing.
- **Why nothing caught it**: the tests have only the intrinsics' own masks and pure operands.
- **Fix and test**: the commit that adds this entry; `vcc/avx-gather-mask.c` and
  `cxx/run/masked-blend-narrowed.cpp` fail without it.
- **Class**: B.
- **Structure**: recognize a constant mask on VIR, where it is a value, not in the AST.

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
