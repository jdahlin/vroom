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
| Random programs of the shape a pass edits, run in VIR's interpreter before and after it | 2026-12-24 (lost store, splat's lane, store behind a load) | slots: `vtest vir-slots`, with loops and late writes; branches, loops and vectors, every pass alone and in random orders: `vtest vir-random`, new functions every night, x86-64's and arm64's; calls and x86 operations open |
| A pass asks what a block holds of a record that editing does not empty | 2026-12-24 (store behind a load) | open |
| The interpreter runs the target's operations, so that `vir-equiv` covers the target's own rows | 2026-12-24 (masks of a blend) | open |
| Whether a class's default-initialization calls a constructor is one question with one answer, asked by every form that makes an object | 2026-12-24 (new without an initializer) | sema has it (`InitializationRules::default_initialize`); the old analysis not |
| The virtual table is laid out of all the class's members, the implicitly declared among them | 2026-12-24 (implicit assignment), 2026-12-29 (implicit `operator==`) | done: `virtual_assignments_declared`, `assign_vtable_slots` |
| What stands between two blocks is part of the block order that branches are lowered from: nothing is emitted between blocks that the order does not have | 2026-12-24 (return instead of a throw) | open |
| The shape of the frame is decided once, from the final records and the final slots; giving out a slot after that is an internal error | 2026-12-24 (saves in the caller's frame) | open |
| A lowering says which of its records reads an operand last; nothing after the allocator concludes it from the VIR instruction | 2026-12-24 (switch on a spilled value), 2026-12-29 (tested pointer) | open |
| A function's epilogue is one list of records, which every way out of it and both writers emit | 2026-12-25 (d8-d15) | open |
| Unwind rows are made from the frame's state at each instruction, not as steps from the row before | 2026-12-24 (exception behind an early epilogue) | absolute offsets on x86-64; open |
| A jump's argument list has its own length | 2026-12-24 (value of one side) | open |
| Every record that can leave a block ends it, in the record's own description, so that no pass has to know which text jumps | 2026-12-24 (store in front of an asm goto) | open: the arm64 lowering marks the place with a label |
| Which bytes of a value an instruction reads is one question, answered from the reader's own type, for every rule that leaves bytes unmade | 2026-12-25 (upper half of a splat) | open |
| Each reason a pass has to refuse has a fixture that was seen to change without it | 2026-12-25 (byte and int latches) | open |
| What is alive is one list; each way out (return, exception, a suspended coroutine's destruction) says what it skips, and recording an entry never depends on which ways out exist | 2026-12-25 (coroutine destroyed inside), 2026-12-30 (jump out of arguments) | open |
| A register move is asked for with the value it moves, so that its width is the value's | 2026-12-27 (result of an invoke) | allocator moves and invoke results; the lowerings' own `x64_mov` open |
| Each instruction form names the class and width of its operands, and one matcher asks for them | 2026-12-26 (registers by their number) | EVEX has it; the other x86-64 families check by hand |
| Whether a value is its bytes or the address of them is part of its type, not something each reader has to ask | 2026-12-26 (tied asm input) | open |
| What a record reads as an operand and what it only keeps of its result are two answers of its description | 2026-12-27 (reload in front of a sum) | open |
| A pass that redirects a register asks the record afterwards whether it still reads the old one | 2026-12-28 (index that is the value) | `x64_copy_rewrite` does; the other passes over records open |
| That an instruction reads the value is asked once, in front of every rule for how it may read it | 2026-12-27 (load in front of an fma) | open: each rule asks |
| A multi-result instruction's outputs are live from the instruction, in the liveness model | 2026-12-15 | see PLAN-invariants.md |
| A checker that does not share the checked code's view | 2026-12-15 | see PLAN-invariants.md |
| The layout of an instruction's data is said by the instruction, not by the type of an operand that a rewrite may replace | 2026-12-29 (switch over a pointer) | one function answers for a switch; the width in the switch itself is open |
| An instruction with an operand only one of its encodings can hold names that encoding | 2026-12-29 (scalar compare) | open: `vexforms.h` is a list, and a missing row is silent |
| Which temporaries a reference extends is marked by the analysis, not passed down by the lowering | 2026-12-30 (`?:`) | open |
| An operand that is evaluated is replaced by its value | 2026-12-30 (`std::nullptr_t`) | open |

## Entries

### 2027-01-02 arm64: d8-d15 restored from `x0` in front of a tail call
- **Symptom**: `simdcomp` stopped with an illegal instruction at `-O2`.  Never on main: the commit that saves d8-d15 in
  pairs and this fix are in the same pull request.
- **Reduced**: a function without calls that needs more than 24 floats and ends in a tail call
  (`src/test/vcc/floats-kept-by-leaf.c`).
- **Root cause**: the frame's restores in front of a tail call are records, and the pairs of d registers are raw words.
  The records number `sp` 32, apart from the zero register's 31, and the word took that number for the field of 5 bits:
  bit 5 went into the second register's field and the base became `x0`.
- **Why nothing caught it**: the epilogue of a `ret` is text, which names `sp`, and a leaf with that many floats and a tail
  call was in no suite.
- **Fix and test**: `a64_frame_pair_record` writes 31 for `sp`; the test fails without it from `-O1`.
- **Class**: a new one: a raw instruction word put together from numbers of another space.
- **Structure**: one typed encoder for raw words that takes the records' registers, or records for these instructions.

### 2027-01-02 A vectorized `a * b - c` is the negative of the sum, on arm64
- **Symptom**: `loop_unroll` of llvm-test-suite prints that its checks failed, at `-O2` for arm64.
  A loop over `a[i] * b[i] - c` in lanes computes `-c - a[i] * b[i]`.
- **Reduced**: `cxx/run/vectorized-product-signs.cpp`.
- **Root cause**: the lowering of a fused product in lanes negates the addend in a register of its
  own, and then chose between `fmla` and `fmls` by both signs, as if the addend was not negated yet.
- **Why nothing caught it**: the fused forms with a negated addend were tested as scalars, and
  vectors as `a * b + c`.  `vir-equiv` runs VIR's interpreter, not arm64's code.
- **Fix and test**: the product's sign alone chooses; `cxx/run/vectorized-product-signs.cpp` was
  seen to fail without the fix.
- **Class**: B.
- **Structure**: none known.

### 2027-01-02 The size of what `calloc` gave was another number
- **Symptom**: Ruby stops at its start with "buffer overflow detected", in a fortified `memset`.
- **Reduced**: `p = calloc(1, 244)`, then `__builtin_object_size(p, 0)` in a function that is inlined: 0 or 1, not 244.
- **Root cause**: `vir/pass/constant-questions.cpp` read a call's arguments from the start of its list, which is their
  count: the size was taken from constants that have nothing to do with the call (#2158, L3).
- **Why nothing caught it**: the tests of the questions asked about variables, none about an allocation.
- **Fix and test**: the arguments are behind the count.  `vcc/object-size-of-allocation.c`.
- **Class**: D.
- **Structure**: each pass reads the list by hand.

### 2027-01-02 A register variable in another register: arm64's `asm("r0")`
- **Symptom**: C, arm64, every level.  The operand of an `asm` that is a variable of `r0` to `r30` is in any register.
- **Reduced**: `register long r asm("r3") = x; asm volatile("hvc %0" :: "r"(r));` used `x0`.
- **Root cause**: the walker read the number of `x` and `w` names alone; another name that the front end had accepted was
  an operand without a register of its own, which any will do for.
- **Why nothing caught it**: clang's test that has these names (`CodeGen/AArch64/inline-asm.c` of suite `asm-clang`) is
  compared for being accepted, and it was.
- **Fix and test**: C's lowering (#2158 L10) makes a name it does not know an error, and knows these.
  `asm-shape/a64-asm-register-variable-names.c`.
- **Class**: D.
- **Structure**: a request that is not understood is an error, never ignored.

### 2027-01-02 A cleanup runs twice: a jump inside a statement expression
- **Symptom**: C, every level and target.  A `goto` to a label in the same statement
  expression runs the cleanups of every scope around the expression, which run again where
  those scopes end: `note(&a)` twice, a lock given back twice.
- **Reduced**: `int a __attribute__((cleanup(f))) = 1; int v = ({ int r = 0; if (n) goto
  skip; r = 1; skip: r; });`
- **Root cause**: the walker finds the scope of each label in one pass over the statements
  before it makes code, which does not enter expressions.  A label it has not seen counted as
  one outside every scope.
- **Why nothing caught it**: each `cleanup` test jumps between statements, and Linux has no
  label in a statement expression with a guard around it.
- **Fix and test**: C's lowering (`c/lower/scopes.cpp`, #2158 L9) has the scope of a label
  from where the label is placed; a jump made before that goes through a block made after the
  body.  `vcc/cleanup_jumps.c`, which failed with the walker.
- **Class**: A.
- **Structure**: nothing is assumed of a label without a scope: the jump waits for it.

### 2027-01-01 `-fno-semantic-interposition`: a library and its program have two copies of one variable
- **Symptom**: a program sets a variable of a shared library, and the library's own functions read the old value.  x86-64 and
  arm64, every level, with `-fPIC -fno-semantic-interposition` (CPython's `--enable-shared`).
- **Reduced**: library `int var = 3; int get(void) { return var; }`, program without `-fPIC` `var = 5; return get();`: 3, with
  clang and gcc 5.
- **Root cause**: the option was taken to be about every symbol.  A copy relocation moves a variable into the program whatever
  the library was promised; only a function stays where it is.
- **Why nothing caught it**: the shape test asked for the wrong code; no test ran a program with such a library.
- **Fix and test**: `codegen_symbol_has_local_name` takes functions alone; `asm-shape/interposition-none.c` and `-a64.c` (`reads`),
  which fail without it.
- **Class**: new: a promise about one kind of symbol used for another.
- **Structure**: none known.

### 2027-01-01 A `preserve_none` function returns its first argument, not the address of its result
- **Symptom**: `%rax` is `%rdi` after a call of a `preserve_none` function that returns a large structure.  x86-64, every level.
- **Reduced**: `asm-shape/x64-preserve-none-result.c`.
- **Root cause**: the register of the address was written down twice, in the walk over the arguments and as `%rdi` in the prologue.
- **Why nothing caught it**: the ABI test returns such a structure, but neither its callers by clang nor ours read `%rax` after the call.
- **Fix and test**: the prologue asks `X64Arguments`; the test fails without it.
- **Class**: new: one fact of a convention in two places.
- **Structure**: each place of a convention is asked of the one walk that knows it.

### 2027-01-01 arm64: a prologue in the middle of the way that needs none
- **Symptom**: a function returns with the stack moved by 16 bytes, or the file does not assemble: a label is undefined.
- **Reduced**: `asm-shape/a64-far-test-in-front-of-late-prologue.c`; Linux's `assign_work`.  Needs `-O2`, no unwind
  tables, an early return without a frame, and assembly whose length is not known.
- **Root cause**: `a64_function_finish` looked up where the prologue goes, and then `a64_test_branch_relax` put a branch
  behind each `tbz` whose label may be far, so that the index was of an earlier record, which was printed as the prologue.
- **Why nothing caught it**: a `tbz` is made two instructions only in a long function or near such assembly, and with
  unwind tables, the default, the prologue is always first.
- **Fix and test**: the place is looked up behind the last pass that adds a record; the shape test was seen to fail without it.
- **Class**: an index of a record kept across a pass that moves records.
- **Structure**: the passes over the finished records take and give back the marker, or the prologue is made of records.

### 2027-01-01 C++: two calls share the lambda of a default template argument
- **Symptom**: with `template <class T, class Tag = decltype([] {})>` every call with the same argument types used one
  specialization, so its static variables and its types were shared.  Every level and target; one day on main.
- **Reduced**: `test/cxx/run/deduction-kept-between-calls.cpp`; found by the review of the change that made it.
- **Root cause**: what deduction gave for a call's arguments is kept for the next call, assuming that a template's
  specialization for some arguments is one.  A lambda-expression in a default argument has another type each time
  ([expr.prim.lambda.closure]/1).
- **Why nothing caught it**: no test called such a template twice with the same types.
- **Fix and test**: a result is not kept when a closure type was made on the way.  The test fails without it.
- **Class**: a cache whose key leaves out what the answer depends on.
- **Structure**: none known.

### 2026-12-31 Rust: a constant named as an argument has the value of another one
- **Symptom**: with `const A: usize = 3; const B: usize = 5;` a `Size<B>` is a `Size<3>`, at every level: a wrong number, or
  valid code refused with "expected `Me<4>`, found `Me<N>`".
- **Reduced**: `src/test/rust/run/constants-as-arguments.rs`; found by rustc's own `consts/unnormalized-param-env.rs`.
- **Root cause**: `Size<B>` is parsed as a type, and `constant_from` made an expression of its path in a local variable.
  `constants_found`, which came the same day, keeps a constant's value by its expression's address: the next local variable
  was at the same one, and got the value of the first.
- **Why nothing caught it**: the front end is wrong before there is VIR; no test had two such constants of one type, and
  `{ B }` and `B * 1` are expressions of the tree.
- **Fix and test**: `Program::value_named` makes one expression in the pool for each path.  The test fails without it.
- **Class**: a table by address, asked for what does not live as long as the table.
- **Structure**: only what is in the unit's pool is a key; a node of the tree is never a local variable that others keep.

### 2026-12-31 A template's static data member is gone from the program, its initializer kept
- **Symptom**: two units initialize `Facet<int>::id`, whose constructor is empty; the first does not use it otherwise.  The
  program crashed on x86-64 when the other unit used it; on arm64 it did not link.  `-O1` and up, ELF.
- **Reduced**: `test/cxx/run/basic.start.dynamic-group-with-its-variable.cpp`; found by fmt's module-test in the nightly.
- **Root cause**: the initializer and its guard are in the variable's COMDAT group.  With the constructor inlined nothing referred
  to the variable, so it was not emitted, and the group stood without it.  The linker keeps the first unit's group.
- **Why nothing caught it**: the tests with such a variable are one unit, or use it in each.  `vlink` reported a reference to a
  dropped definition on arm64 only; on x86-64 the address was 0.
- **Fix and test**: a variable whose initializer joins its group is kept, as clang keeps it.  The test fails without it at `-O1`
  and up.  `vlink` has one check for both processors (`vlink-opts`' `undefined-discarded-x86-64`).
- **Class**: what is emitted together is decided apart.
- **Structure**: a group is one record that lists its members, and what is unused is dropped a whole group at a time.

### 2026-12-31 C rotates a value of an odd width by a negative count to the wrong place
- **Symptom**: `__builtin_stdc_rotate_left(x, -1)` of an `unsigned _BitInt(37)` turned `x` left by 6, not right by 1.
  Every width that is no power of two, every level and target, constants too; C++ was right.
- **Reduced**: `test/vcc/stdc_rotate_bitint.c`; found by comparing C's rotations with clang's while giving them one text.
- **Root cause**: the count was converted to an unsigned type before its remainder was taken, and 2^32 is no multiple of 37.
- **Why nothing caught it**: negative counts were tested at 8, 16, 32, 64 and 128 bits only.
- **Fix and test**: the remainder is taken of the count as it is (`body_rotate`).  The test fails without it.
- **Class**: an identity of powers of two, used for every width.
- **Structure**: none known.

### 2026-12-31 An always_inline function's frame address is its own
- **Symptom**: `__builtin_frame_address(0)` and `__builtin_return_address(0)` in an `always_inline` function gave that function's
  frame and return address; clang inlines it, and both are the caller's.  Seen in C++ at `-O2` on x86-64; the inliner is every language's and target's.
- **Reduced**: `test/cxx/run/always-inline-frame-address.cpp`; found by writing `__builtin_dwarf_cfa` as such a function.
- **Root cause**: the inliner refused every function that asks for its frame, `always_inline` or not, and said nothing.  For another
  function that is right (inlining it would change the answer), for this one it is what the program asked for.
- **Why nothing caught it**: the tests of `always_inline` look at results that do not depend on whether the call is there.
- **Fix and test**: `shape_of` lets both operations through for an `always_inline` function.  Without the fix `-O2` was seen to call it.
- **Class**: an inlining that is a promise, treated as an optimization.
- **Structure**: a call of an `always_inline` function that the inliner leaves is reported with its reason; open.

### 2026-12-31 C folds a NaN's payload away
- **Symptom**: `(float)__builtin_nan("0x123456789abcd")` folded to `7fc00000`; the conversion at run time and clang give `7fc91a2b`.
  Every conversion between floating types that drops or adds bits, every level and target.
- **Reduced**: `test/vcc/float_nan_folds.c`; found by comparing 1,300 folded conversions with clang's.
- **Root cause**: `softfloat_truncate` answered every NaN with the default one.  The analysis kept a payload in binary128 beside it
  for some paths, so that only a conversion to the narrower type lost it.
- **Why nothing caught it**: tests ask whether a value is a NaN, not which.
- **Fix and test**: `softfloat_truncate` keeps the bits that fit, and quiets.  The test fails without it.
- **Class**: a constant folded by another rule than the instruction's.
- **Structure**: one conversion for constants (`constant_number_convert` over `common::float_round`), which both front ends' arithmetic is.

### 2026-12-31 C compares a half with an integer beyond its range as if it were finite
- **Symptom**: `__builtin_islessgreater((_Float16)__builtin_inff(), 100000)` folded to 1; at run time, in C++ and in clang it is 0.
- **Reduced**: `test/vcc/float_compare_folds.c`.
- **Root cause**: C's folding compared the integer's exact value, not the value converted to the other operand's type
  ([C23 6.3.1.8]), which is an infinity.
- **Why nothing caught it**: the builtins' tests had two floating operands.
- **Fix and test**: the operand is converted first (`common::float_of_integer`).  The test fails without it.
- **Class**: a constant folded by another rule than the instruction's.
- **Structure**: as for the entry above: `frontend::fold_float_compare` is one function for both front ends.

### 2026-12-30 A volatile member's initializer is dropped, and `++` stores half a complex number: C
- **Symptom**: `struct S { volatile int a : 3; } s = {v};` in a function had no store of `a` (#1954); `++*p` of a
  `volatile _Complex float` stored the real part alone where clang stores both (#2007).  `-O1` and up, every target.
- **Reduced**: `test/volatile/initializer.c`, `test/volatile/wide-values.c`.
- **Root cause**: an initializer's stores took the qualifier of the whole object, not the member's.  The increment is lowered
  to an assignment of the part that changes.
- **Why nothing caught it**: the volatile suite had volatile objects, no volatile member of one that is not.
- **Fix and test**: `walk_initializer_elements_store_t` asks each element's type; `complex_increment` writes both parts of a
  volatile object.  The counts of both files differ without it.
- **Class**: a qualifier that a lowering does not carry.
- **Structure**: a store is made from an lvalue whose type has the qualifier; no caller sets it beside.

### 2026-12-30 `#pragma pack` inside a struct packs that struct: C
- **Symptom**: `struct A { char c;` / `#pragma pack(1)` / `int i; };` had size 5, not 8; the other way around a struct
  begun under `pack(1)` was laid out without it (#1867).  Every level and target.
- **Reduced**: `test/vcc/pragma-pack-in-struct.c`.
- **Root cause**: the layout is computed at the closing brace and read the packing in force there.  Clang takes the one where
  the body starts.
- **Why nothing caught it**: the tests of the pragma change it between structs.
- **Fix and test**: `record_body_parse` keeps the value from the opening brace.  The test returns 1 without it.
- **Class**: state read later than the point it belongs to.
- **Structure**: `layout_record` is given the packing; it reads no parser state.

### 2026-12-30 A temporary bound through `?:` is destroyed too early
- **Symptom**: `const T &r = c ? T(1) : T(2);`, and the same through a cast or for a static, left `r` bound to a destroyed
  object (#1889, #1984).  Every level and target.
- **Reduced**: `test/cxx/run/class.temporary-extended-through-conditional.cpp`.
- **Root cause**: whether a temporary's lifetime is the reference's was passed down by each form of expression.  The conditional
  operator dropped it for its operands, and two casts did not hand it on.
- **Why nothing caught it**: the run tests of [class.temporary]/6 bind through base subobjects, members and subscripts.
- **Fix and test**: `extended_address` and `initialize_conditional` pass it on.  The test fails without it.
- **Class**: a rule of the standard's list of forms with forms left out.
- **Structure**: the analysis marks the temporaries that are extended, once; the lowering only reads the mark.

### 2026-12-30 A call returning `std::nullptr_t` is made twice when assigned
- **Symptom**: `p = none();` called `none` twice (#1890).  Every level and target; `sema-nullptr.expect` held the wrong answer.
- **Reduced**: `test/cxx/run/sema-nullptr.cpp`.
- **Root cause**: the assignment has already evaluated its right operand when the conversion to a null pointer evaluates
  its operand for the effects alone; that path did not ask whether the value exists.
- **Why nothing caught it**: the test's expected status was blessed from vcc's own result.
- **Fix and test**: `discarded` returns for the operand of the assignment under way.  The test returns 1 without it.
- **Class**: an expression lowered twice.
- **Structure**: an operand that is evaluated is replaced by its value, so that no path can lower it again.

### 2026-12-30 An explicitly specialized inline variable is not initialized
- **Symptom**: `template <> inline int v<int> = f();` never called `f` when nothing in the unit named the variable (#1886).  Every
  level and target.
- **Reduced**: `test/cxx/run/temp.expl.spec-inline-variable-initialized.cpp`.
- **Root cause**: such a variable was skipped as an implicit instantiation is, which exists only where it is used.
- **Why nothing caught it**: the run tests used the variables they specialized.
- **Fix and test**: `explicit_variables` keeps one whose initializer has effects.  The test fails without it.
- **Class**: a definition dropped because nothing names it.
- **Structure**: none known.

### 2026-12-30 The linker cuts a value that does not fit its field
- **Symptom**: a 16- or 8-bit relocation, or a 32-bit thread-local offset, of a value out of range was written cut, without an
  error (#1974).  x86-64, and 16 bits on arm64.
- **Reduced**: `test/vlink-opts/range/`.
- **Root cause**: the range was checked type by type, and these types had no check.
- **Why nothing caught it**: the suites link programs whose values fit.
- **Fix and test**: the ranges of lld.  The cases `range-*` link without it.
- **Class**: a narrowing without a check.
- **Structure**: one function that writes a field from its width and signedness and checks both.

### 2026-12-30 A local aligned past 64 bytes is not, on WebAssembly
- **Symptom**: `_Alignas(128)` and more on a C local, or a record parameter in memory: its address was only a multiple of 64.
  Seen on wasm32, `-O1` and up.  Never on main: it came with C's functions inlined on VIR.
- **Reduced**: `test/vcc/align_local.c`, `test/vcc/vir_overaligned_memory_arg.c`; found by CI's wasm job.
- **Root cause**: `slot_places_share` and `slot_places_pack` move the places of a saved function's slots by a multiple of 64,
  taken as the most any slot is aligned to.  The frame's layout trusts a place to be a multiple of the slot's alignment.
- **Why nothing caught it**: the tests run on x86-64 and passed; the wasm run tests need a sysroot that only CI has.
- **Fix and test**: the multiple is the largest alignment of the function's slots.  Both tests failed in CI without it.
- **Class**: a constant that stands for the largest of something nobody asked about.
- **Structure**: the layout checks that a place is a multiple of the alignment, and says so where it is not.

### 2026-12-30 A jump out of a call's arguments leaves those already made undestroyed
- **Symptom**: `take(Loud('a'), ({ if (done) goto out; 3; }))` never destroys `a` when it jumps.  Every level: with Microsoft's ABI
  for every class, elsewhere for `trivial_abi` ones.  clang for Windows does the same.
- **Reduced**: `test/cxx/run/stmt.jump-out-of-arguments.cpp`; found by `sema-range-for-temporaries` run for Windows.
- **Root cause**: a parameter object the callee destroys was recorded as one that only an exception undoes, since the caller has
  nothing to do once the call is made.  A `goto`, `return`, `break` or `continue` before the call leaves it as an exception does.
- **Why nothing caught it**: the tests of such jumps use classes that the caller destroys, and did not run for Windows.
- **Fix and test**: the jumps out of the arguments destroy them when the call takes them over (`Lowering::hand_over`).  The test
  fails without it on Linux and on Windows.
- **Class**: as 2026-12-25's (coroutine destroyed inside).
- **Structure**: that entry's: each way out says what it skips.

### 2026-12-30 C++, Windows: a bit-field that begins beyond bit 255 of its unit is at the wrong place
- **Symptom**: in `struct { unsigned _BitInt(1000) a : 700, b : 9; }` writing `b` changed `a`.  Every level, Microsoft's layout alone.
- **Reduced**: that class; `test/cxx/run/bit-int-wide-bit-field.cpp`, run for Windows.
- **Root cause**: the model holds where a bit-field begins in its unit in 8 bits, and the layout cut 700 to them.
- **Why nothing caught it**: the test ran for the Itanium ABI alone, whose layout names a field by a nearer unit.
- **Fix and test**: a field of a unit wider than 128 bits is named by the word it begins in.  The test fails without it.
- **Class**: a value narrowed without a check.
- **Structure**: a conversion to a field's width that is an internal error when it loses bits.

### 2026-12-30 A base made from a prvalue is not moved
- **Symptom**: `struct D : B { D() : B(make()) {} }` had the prvalue made in the base itself; B's move constructor did not
  run.  Also for a constructor that delegates to one taking its own class.  Every level and target.
- **Reduced**: `test/cxx/run/class.copy.elision-base-from-prvalue.cpp`; found by comparing `-fno-elide-constructors` with clang.
- **Root cause**: [dcl.init]/17.6.1 was applied to every destination.  A base's tail may hold a member of the derived class,
  which what makes a complete object may write (CWG2403), so clang moves there in every edition.
- **Why nothing caught it**: the run tests of elision had variables, results and arguments, no base from a prvalue.
- **Fix and test**: `InitializationRules::from_prvalue` asks what is initialized.  The test fails without it.
- **Class**: a rule of complete objects applied to a subobject.
- **Structure**: whether a prvalue may be made in place is one question, asked with the entity (`from_prvalue`).

### 2026-12-30 `musttail` behind an `if` is an ordinary call: C
- **Symptom**: `if (!n) __attribute__((musttail)) return g(1);` compiled to a call and a return, at every level and target, without
  a word.  A long chain of them overflows the stack.
- **Reduced**: the line above.  With braces around the statement, as `[[clang::musttail]]`, or as C++ it was a jump.
- **Root cause**: a statement's attributes are read in four places; the one for a statement that is not in a block's list read
  `__attribute__` and did not pass `musttail` on.
- **Why nothing caught it**: `vcc/musttail` has the statement, on a path that each chain takes once.
- **Fix and test**: `statement_parse` notes it.  `vcc/musttail-stack-guard` and `asm-shape/a64-musttail-stack-guard` fail without it.
- **Class**: an attribute that is accepted and dropped.
- **Structure**: one function that reads a statement's attributes and says what they mean, for all the places.

### 2026-12-30 A pure function's call is deleted though it makes the result object: Windows' ABI
- **Symptom**: `cxx/run/pure-function-objects-in-memory` returned 1 on arm64 Windows at `-O1`: the object a function declared
  `pure` returns was never made.  On x64 Windows the same for a member function.
- **Reduced**: `test/asm-shape/arm64-windows-pure-calls-in-memory.cpp` and `x64-windows-`; found by the `windows-arm64` job, whose sample of `cxx/run`
  had not had the program before.
- **Root cause**: the fix of 2026-12-29 finds a result in memory by the signature's sret group.  Where Microsoft's ABI passes
  the result's address as an ordinary parameter (a member function's; on arm64 also a class's that no register returns), the front
  end lowers it as one, and VIR sees a pure call of pointers.
- **Why nothing caught it**: the asm-shape test of the first fix is for x86-64 Linux, and the Windows jobs run a sample.
- **Fix and test**: by Microsoft's ABI a function that returns a class gets neither flag from the front end.  The
  tests lose their calls without it.
- **Class**: as 2026-12-29's.
- **Structure**: a parameter that is the result's address says so in the signature, whatever register it is in.

### 2026-12-29 A vector loop that carries its counter starts each trip from the wrong round
- **Symptom**: `d[i] = before; before = i;` stored 3 where 7 belongs, once every eight elements.  `-O2` and up, every target
  whose loops hold two vectors a trip.
- **Reduced**: `test/cxx/run/vectorized-previous-counter.cpp`; found by random loops compared with `-O0`.
- **Root cause**: a carried value's lanes are renamed for each copy of the unrolled body, looked for among the copied
  instructions only.  Since counters have lanes of their own (`series_make`), what is carried can be a parameter of the body, which
  is among the names in front of those.  The next trip took the first round's lanes.
- **Why nothing caught it**: the tests of carried values carry a load.
- **Fix and test**: all of the round's names are searched.  The test fails without it.
- **Class**: a list of renamed values searched in one part, by what could be in it when it was written.
- **Structure**: one map from a value to its copy in a round, which every reader asks.

### 2026-12-29 x86-64: a pointer that is tested and then read through is never loaded
- **Symptom**: `if (p && p->x)` in a loop over a static array crashes, `-O1` to `-O3`: `cmpq $0, items(%rip)`, then
  `cmpw $0, 4(%rax)` with an `%rax` that nothing wrote.  PostgreSQL's `test_tidstore` ended with signal 11.
- **Reduced**: `for (int i = 0; i < items.count; i++) { check(&items.all[i]); use(i); }`, where `check` tests its pointer
  and then `p->position`.
- **Root cause**: `vir_value_dies_at_reader` says that a load's register dies at its one reader, so that the load may go
  into that instruction.  It knew that a `trunc`, a `bitcast` and the pointer casts can be no instruction, whose own
  readers then read the load's register.  The first turn of a rotated loop reads `ptradd p, 0`, which is no instruction
  either; so is an extension of a value whose upper half is clear.
- **Why nothing caught it**: the suites' loops over globals do not test the address; the crash is in a test module of
  PostgreSQL, whose port runs at night.
- **Fix and test**: `may_be_no_instruction` in `arch/x64/vir/folds.cpp` names every operation that can lower to
  nothing, with its constant; `asm-shape/x64-tested-pointer-stays-loaded.c`, which fails without it.
- **Class**: A.
- **Structure**: the lowering says which of its records reads an operand last (the row for 2026-12-24).
### 2026-12-29 C++: a thread_local variable named by a discarded expression is not initialized
- **Symptom**: `(void)&local;`, `local;` and `(void)local.member;` ran neither the constructor nor, when the thread ended, the
  destructor.  Every level and target.
- **Reduced**: `test/cxx/run/thread-local-discarded.cpp`; found by `vtest own-toolchain`'s `throw.cpp`.
- **Root cause**: `discarded` did for a name only what emits the variable; that naming one of a thread is a call of its wrapper was
  known to `address` alone.
- **Why nothing caught it**: every test of `thread_local` reads or writes the variable.
- **Fix and test**: `discarded` calls the wrapper too.  The test returns 1 without it.
- **Class**: an effect tied to the value of an expression.
- **Structure**: none known; what an odr-use does could be one function, asked by both.

### 2026-12-29 C++: saturating arithmetic of a narrow `_BitInt` saturates at its register's limits
- **Symptom**: `__builtin_elementwise_add_sat` of two `_BitInt(7)` 60 is -8, not 63.  Every level and target, run time and constant
  evaluation.
- **Reduced**: `_BitInt(7) f(_BitInt(7) a, _BitInt(7) b) { return __builtin_elementwise_add_sat(a, b); }`; found by comparing every
  elementwise builtin at every kind of width with clang when the wide types were added.
- **Root cause**: the bounds were those of the scalar that carries the value (8 bits), and the sum was then cut to 7.
- **Why nothing caught it**: the builtins' tests use `int` and vectors, whose width is their scalar's.
- **Fix and test**: the type's own width bounds it; `test/cxx/run/bit-int-elementwise.cpp` fails without it.
- **Class**: a value's width taken from its container.
- **Structure**: `VectorLowering::saturated` is given the expression, not a scalar: the width is asked of the type.

### 2026-12-29 C++: a constant reduction of `__int128` lanes loses the high half
- **Symptom**: `__builtin_reduce_mul(W{-6, 7})`, `W` two lanes of `__int128`, was 0xffffffffffffffd6.  Constant evaluation, so every
  level; the lowered one was right.
- **Reduced**: that expression; found by the run test of vectors of `long double`, which converts them.
- **Root cause**: the evaluator folded a reduction's lanes with `elementwise`, whose operands are one word.  The elementwise builtins
  asked first whether the type has two; the reductions, added beside them, did not.
- **Why nothing caught it**: no test reduces lanes wider than 64 bits.
- **Fix and test**: `elementwise_wide` has the reductions; `test/cxx/run/vector-long-double.cpp` fails without it.
- **Class**: a two-word value read as one word.
- **Structure**: evaluation's operations take a `ConstantValue`, not its low word (`evaluated.value`), so that dropping the high half
  has to be written.

### 2026-12-29 C++: `this` converted to a pointer to a virtual base in a base's initializer
- **Symptom**: a crash, or a wrong pointer, in the constructor.  Every level, every target with the Itanium ABI.
- **Reduced**: `struct C : virtual A, B { C() : B(this) {} };` with `B(A *)`; found by running GCC's `g++.dg` run tests.
- **Root cause**: the virtual base is found through the virtual table, and the constructor stored its pointers behind all the bases.
  That nothing reads them before was assumed; [class.cdtor]/3 allows this conversion.
- **Why nothing caught it**: the tests of virtual bases pass `this` in bodies and member initializers.
- **Fix and test**: the pointers are stored in front of such an initializer too, as clang does;
  `cxx/run/this-to-virtual-base-in-base-initializer.cpp` crashes without it.
- **Class**: an order of construction taken for granted.
- **Structure**: a conversion that reads the virtual table while its pointer is not stored is an internal error.

### 2026-12-29 C++: `typeid((x, *p))` of a null `p` crashes
- **Symptom**: a null pointer is read in place of a thrown `std::bad_typeid`; behind a comma or in a conditional.  Every level.
- **Reduced**: `cxx/run/typeid-null-pointer-behind-comma.cpp`; found by `g++.dg/rtti/typeid10.C`.
- **Root cause**: the lowering asked whether the operand is an indirection, not whether it designates what one does.
- **Why nothing caught it**: the tests of a null pointer write `typeid(*p)`.
- **Fix and test**: `designates_pointee` looks through both operators, as clang; the test crashes without it.
- **Class**: a question asked of the outermost node only.
- **Structure**: none known.

### 2026-12-29 C++: the temporary of a discarded immediate invocation is not destroyed
- **Symptom**: `A{};` with a `consteval` constructor does not run `~A`.  Every level and target.
- **Reduced**: `cxx/run/consteval-temporary-destroyed.cpp`; found by `g++.dg/cpp2a/consteval27.C`.
- **Root cause**: a constant's evaluation has no effect, so `discarded` dropped it; the destruction of its object has one.
- **Why nothing caught it**: the tests of immediate invocations use the value.
- **Fix and test**: a constant of a class with a destructor that does something makes its temporary; the test fails without it.
- **Class**: an object taken for its value.
- **Structure**: none known.

### 2026-12-29 C++: `i[p]` evaluates `p` first
- **Symptom**: the side effects of `index()[pointer()]` in the wrong order, in constant expressions too.  Every level and target.
- **Reduced**: `cxx/run/subscript-integer-first-order.cpp`; found by `g++.dg/cpp1z/eval-order3.C`.
- **Root cause**: the analysis keeps a sum's pointer as the left operand; the order they were written in was not kept.
- **Why nothing caught it**: the tests of [expr.sub]'s order have the pointer first.
- **Fix and test**: such a sum is marked `right_first`, which the lowering and the evaluator follow; the test fails without it.
- **Class**: a normal form that loses what the source said.
- **Structure**: a node keeps its operands in source order, and says which is the pointer.

### 2026-12-29 C++98: a destructor that throws calls `std::terminate`
- **Symptom**: the program ends where a handler should run.  `-std=c++98`, every level and target.
- **Reduced**: `cxx/run/destructor-throws-before-cxx11.cpp`; found by `g++.dg/eh/dtor3.C`.
- **Root cause**: [except.spec]/8's implicit exception specification was given in every edition; C++11 brought it.
- **Why nothing caught it**: the C++98 tests are of what is refused, not of what runs.
- **Fix and test**: a row of `language-features.h` ([diff.cpp03.class]/2); the test ends in `abort` without it.
- **Class**: a rule of a later edition applied to an earlier one.
- **Structure**: none known.

### 2026-12-28 C on wasm: a union of one scalar is passed by its address
- **Symptom**: a function that takes or returns such a union, or a structure of one, disagreed with clang's objects and
  with vcc's own C++, in variadic calls too.  wasm32 and wasm64, every level.
- **Reduced**: `union U { int a; }; int take(union U u) { return u.a; }`; found by a review that mixed objects with clang's.
- **Root cause**: `wasm_abi_single_element` asked for a structure; clang's `isSingleElementStruct` is of any record.
- **Why nothing caught it**: the suites compile both sides with vcc, and `abi`'s types have no union of one member.
- **Fix and test**: any record; `test/asm-shape/wasm-single-member.c` fails without it.
- **Class**: a wrong layout (ABI).
- **Structure**: one classification for C and C++: the two front ends have one each.

### 2026-12-28 wasm: `-fno-builtin-floor` and the program's own `floor`
- **Symptom**: the call of a program's own function was `f64.floor`.  wasm32 and wasm64, every level.
- **Reduced**: `test/asm-shape/wasm-no-builtin-name.c`; found by review.
- **Root cause**: `math_instruction` asked for `-fno-builtin` and not for the names given one by one.
- **Why nothing caught it**: no test gives the option for a function that is an instruction.
- **Fix and test**: `cc::builtin_is_enabled` answers both, for C++'s driver too; that test fails without it.
- **Class**: a name taken for the library's.
- **Structure**: the option is asked through one function; the raw bits are still read in five places of the code generator.

### 2026-12-28 x86-64: `p[i] = i` stores at a register nobody set
- **Symptom**: a crash, or stores at wrong addresses.  `-O1` and up: a loop with an `unsigned` index that is also the value stored.
- **Reduced**: `vcc/store-index-as-value.c`; found by random loops for the vectorizer, one program of 1500, in a loop it left alone.
- **Root cause**: a copy of a register is taken away when all its readers can read the original.  Which fields of a record are such
  readers is one table (`x64_copy_fields`), with the index of a load or store in field 3; the loop that rewrites them stopped at
  field 2.  A store that reads the copy twice had its value rewritten, which counted as done, and its index left.
- **Why nothing caught it**: a load or store that reads the copy as its index alone is refused, so the copy stays: only slower.  It
  takes a value that is also its own index.  `-fvir-check` checks the allocation, which was right; this pass runs behind it.
- **Fix and test**: the commit that adds this entry; the test crashes without it.
- **Class**: a table and the loop over it with a bound of its own.
- **Structure**: after a rewrite the record's effects are asked again: reading the old register still is an internal error.

### 2026-12-27 x86-64: a vector load in front of an fma that does not read it is lost
- **Symptom**: the value loaded was 0, and the fma computed with the memory in place of a factor.  `-O2` and `-O3`, vectors of 256
  and 512 bits of floats, with a load, an unrelated `_mm256_fmadd_ps` right behind it, and then the load's one use.
- **Reduced**: `vcc/avx-load-in-front-of-fma.c`; found by a review of #1758, which had the same mistake for scalars.
- **Root cause**: `x64_vir_next_reads_memory` says whether the next instruction, the value's one reader, can have it in memory.  That the
  next instruction is the reader was never established: the value has one use, somewhere.  The other rules of the function
  find out as they look at which operand it is; an fma can read any of its three from memory, so its rule looked at none.
- **Why nothing caught it**: intrinsic programs load right in front of the use, so the fma was the reader.  `vcc/avx-load-fold.c`
  tests that loads are folded, no case has a load that must not be.  `vir-equiv` does not run x86 operations.
- **Fix and test**: the commit that adds this entry; the test's floats, at both widths, fail without it.  The other folds of
  `folds.cpp` were read for the same: each names the operand.
- **Class**: a comment ("its one reader") taken for a check.
- **Structure**: whether the next instruction reads the value is one question in front of the rules for its form.

### 2026-12-27 Static members of templates initialized before what they use, or never (C++)
- **Symptom**: a template's static data member or variable read another's zeros when the program started, where that one was
  reached through a chain, a function or a nested class; one named only in `if (false)`, in an inline or static function that
  nothing calls, or (from `-O1`) in a comparison of addresses that folds was never initialized, its effects lost.
- **Reduced**: `test/cxx/run/basic.start.dynamic-templates-after-what-they-use.cpp`,
  `test/cxx/run/temp.inst-static-member-named-where-nothing-runs.cpp`; found while building Qt, whose resources and metatypes
  register themselves so.
- **Root cause**: an initializer's place in `.init_array` was that of its function's symbol, made when the lowering first met
  the variable, so what an initializer uses came after it.  And a variable was made only where emitted code names it, though
  its instantiation has effects of its own.
- **Why nothing caught it**: the standard gives these no order ([basic.start.dynamic]/1), so the tests avoided asking; clang
  instantiates what an initializer uses before it, and programs rely on that.  The tests of unused functions have no variable
  with effects in them.
- **Fix and test**: `order_of_initializers()` walks what each initializer's code names, by the functions it calls too, and
  `Attrs::start_order` places the entries; `kept_instantiations()` makes the odr-used variables
  (`TemplateRules::odr_use()`) whose initialization or destruction has effects.  Both tests failed without it;
  `basic.def.odr-template-variables-initialized.cpp` holds which variables those are.  What an initializer reaches by a
  virtual call alone is not seen.
- **Class**: an order that follows from when something was first met.
- **Structure**: the order of initialization is computed from the dependencies, once every body exists, not left by the lowering.

### 2026-12-27 C, x86-64: a function that uses `FLT_ROUNDS` is missing from the object
- **Symptom**: `v++ -c` exits with 0 and writes an object without the function, at every level; CPython's link
  failed for `PyFloat_GetInfo` and `_Py_dg_strtod`.
- **Reduced**: `int f(void) { return __builtin_flt_rounds(); }`
- **Root cause**: the walker had only arm64's lowering, and gave the function up with the reason that means "an error
  was reported" without reporting one; `virbuild_function_compile` returned quietly on that reason.
- **Why nothing caught it**: the builtin's C test compiled its body for arm64 alone, and said so in a comment; the C++
  front end has its own lowering, which was tested.
- **Fix and test**: the x87 control word's rounding mode as C's (`flt_rounds_body_build`); a function given up while the
  unit has no error is an error now.  `src/test/vcc/builtin_flt_rounds.c`, which did not link before.
- **Class**: a refusal that is not reported.
- **Structure**: the reason a function was not built carries whether it was reported, given only by what reports it.

### 2026-12-27 C++: `inner::g(x)` in a template calls a function of the namespace around `inner`
- **Symptom**: a qualified call with a dependent argument, of a function that the named namespace has through a
  using-directive, called a function of the same name in an enclosing namespace, or was refused where that one does not
  take the arguments; sema, every level and target.
- **Reduced**: `namespace o { int g(...); } namespace b { template <class T> int g(T); } namespace o { namespace i { using
  namespace b; template <class U> int f() { return i::g(U()); } } }`: `f<int>()` calls `b::g<int>`.  Seen as a refusal in
  Boost.Log, where Boost.Assert and Boost.MPL each have an `assertion_failed`.
- **Root cause**: the instantiation looked the callee's name up again from the scope it keeps, by unqualified lookup,
  although for a qualified name that scope is the qualifier's.  Unqualified lookup finds a nominated namespace's names
  outside the namespace with the directive ([namespace.udir]/2), behind what is declared in between.
- **Why nothing caught it**: the two lookups agree where the namespace declares the name itself, as in every test.
- **Fix and test**: `Substitution::found_at_definition` looks a qualified name up by [namespace.qual]/2;
  `cxx/run/namespace.qual.replayed-in-instantiation.cpp`, which fails without it (the reduced program printed 100 for 3).
- **Class**: the front end chooses another entity than the program names.
- **Structure**: a dependent name carries what its lookup found, not the means to repeat it.

### 2026-12-27 C++: a class template's member function with the attribute `used` is not emitted
- **Symptom**: `template <class T> struct S { __attribute__((used)) static void f() { ... } };`: the implicit instantiation of `S<int>`
  neither defined nor emitted `f`, nor the static data members it uses, whose initializations never ran; nor was a function template's
  specialization that only a template argument names.  All levels and targets.
- **Reduced**: `cxx/run/attribute-used-of-instantiated-member.cpp`; found by 26 of Boost.Serialization's tests ("unregistered class").
- **Root cause**: the attribute was read for functions that are no templates' alone.
- **Why nothing caught it**: the tests of `used` had plain functions.
- **Fix and test**: `define_kept_members()` asks for the definitions with the class, `kept_instantiations()` emits them; the test fails before.
- **Class**: an attribute not carried from the pattern to its instantiation.
- **Structure**: one question, `asked_of()`, for a declaration's attributes, asked wherever a function is chosen to be emitted.

### 2026-12-27 C++: an lvalue of `std::nullptr_t` that is read is not evaluated
- **Symptom**: with `std::nullptr_t &f();`, neither `int *p = f();`, `f() == nullptr` nor `std::nullptr_t x = f();` called `f`; an
  exception it throws was lost.  All levels and targets.  `constexpr int *p = f();` was accepted.
- **Reduced**: `cxx/run/conv.lval-nullptr-glvalue-evaluated.cpp`; found by Boost.JSON's value and value_to tests.
- **Root cause**: the evaluator gave the null value of any glvalue of the type, constant or not, and code is made of what has a value.
- **Why nothing caught it**: the tests converted calls that return `std::nullptr_t` by value.
- **Fix and test**: the glvalue is evaluated first, its object not read; the test fails before.
- **Class**: a value known from the type alone, the operand's effects forgotten.
- **Structure**: a value the evaluator gives has evaluated every operand.

### 2026-12-27 C++: an address through a narrower integer keeps all its bits in static data
- **Symptom**: `long w = (long)(unsigned)(intptr_t)&g;` at namespace scope held the whole address.  All levels and targets.
  Beside it, `const void *p = (const void *)(intptr_t)&f;` was initialized by code: a weak one exported by a program and by a
  library it loads was set in the program only, and the library's stayed null.
- **Reduced**: `cxx/run/basic.start.static-address-through-integer.cpp`; found by Boost.DLL's load_all, whose aliases are of the second form.
- **Root cause**: `Evaluator::fold_value()` stripped every integral conversion of a value of eight bytes, whatever its operand's size,
  and stopped at a conversion of an integer to a pointer.
- **Why nothing caught it**: the test of the folding converted between words only.
- **Fix and test**: `held_address()` goes through words alone, in both directions, and adds integers; the test fails before.
- **Class**: a conversion skipped by the type it makes, not the one it takes.
- **Structure**: one function says which operations keep an address.

### 2026-12-27 C++: a base's trivial `operator=` made visible writes the whole derived object
- **Symptom**: with `struct D : B { int t; using B::operator=; };` and a trivially copyable `B`, `d = b` copied `sizeof(D)` bytes
  to `d` from `b`: `t` got what follows `b`, and with a second base the first one was written.  All levels and targets.
- **Reduced**: `cxx/run/namespace.udecl-trivial-assignment-of-base.cpp`; found by Boost.Beast's filtering_cancellation_slot.
- **Root cause**: `class_assignment()` made the trivial assignment of the left operand as written, without the conversion to the
  class of the member chosen ([over.match.funcs]/5), which the call `d.B::operator=(b)` and a nontrivial one got.
- **Why nothing caught it**: tests of `using B::operator=` had one written by the user.
- **Fix and test**: the operand is converted to the member's class; the test fails before.
- **Class**: a short cut for a trivial member that leaves out a step of the call.
- **Structure**: the trivial case is decided after the implicit object argument is converted.

### 2026-12-27 C++: a base's pointer to member taken as a template argument of the derived class's type
- **Symptom**: with `template <class C> char has(Same<void (C::*)() const, &C::check> *);`, `has<D>(0)` was chosen for a `D` that only
  inherits `check()`, so a detector of a class's own member function said yes and the member ran twice.  All levels and targets.
- **Reduced**: `cxx/run/temp.arg.nontype-no-base-member-pointer-conversion.cpp`; found by 8 of Boost.Contract's tests.
- **Root cause**: `allowed_conversions()` lists what a converted constant expression may not contain ([expr.const]/10) and left
  out the pointer-to-member conversion ([conv.mem]/2).
- **Why nothing caught it**: tests gave such parameters pointers to the class's own members.
- **Fix and test**: the conversion is refused; the test fails before.
- **Class**: a list of what is refused, whose default is to accept.
- **Structure**: the list is the standard's, of what is allowed.

### 2026-12-27 C++: a handler and `typeid` of a class template's member class are of the pattern's class
- **Symptom**: in `template <class T> struct A { struct S {}; ... }`, `catch (const S &)` did not catch a thrown `S` (the program
  terminated or took `catch (...)`), and `typeid(S)` was neither `typeid(A<int>::S)` nor different from `A<char>`'s.  Also an
  enumeration, `S *` and `int S::*`.  Every level and target.
- **Reduced**: `cxx/run/except.handle-member-class-of-current-instantiation.cpp`; found by 20 of Boost.Contract's tests.
- **Root cause**: the substitution decided again only a type that is dependent; a member class of the current instantiation is
  not (`Type::is_dependent()`), though each instantiation has its own ([temp.dep.type]/1).  The handler's node also
  recorded the type without its reference, and `is_instantiation_dependent()` did not look into a pointer to member.
- **Why nothing caught it**: the tests' handlers in templates named types that depend on a parameter directly.
- **Fix and test**: both ask `is_instantiation_dependent()`, and a pattern's handler keeps its type as written.  The test fails before.
- **Class**: a type kept from the pattern, as a class template's own member template as an argument (below).
- **Structure**: a type a pattern's node holds goes through the substitution always; `is_dependent()` is no test for skipping it.

### 2026-12-27 C++: `&x` of the current instantiation takes the built-in address
- **Symptom**: in a class template, `&x` of an object of the template's own class was the object's address although
  an `operator&` for the class is found at the instantiation; every level and target.  A constrained `operator&`
  template declared before it was an error instead.
- **Reduced**: `cxx/run/temp.dep-address-of-current-instantiation.cpp`; the error found by Boost.Phoenix' lazy lists.
- **Root cause**: `overloads_by_argument` left `&` out of the operators that are dependent when an operand is of the
  current instantiation ([temp.dep]/2), since `&` has a built-in meaning of any class.
- **Why nothing caught it**: no test had an `operator&` for a class template's own objects.
- **Fix and test**: `&` is dependent as the others are; `cxx/run/temp.dep-address-of-current-instantiation.cpp`.
- **Class**: as the entries for two-phase lookup: a rule decided at the definition.
- **Structure**: the operators that wait are all but those the standard makes members alone.

### 2026-12-27 C++: a dependent argument of an alias template keeps its own type
- **Symptom**: with `template <unsigned char N> using S = Number<(N << 1) + sizeof(N)>;`, `S<M>` of a template's `int M` was
  `Number<2 * M + 4>` for `Number<2 * M + 1>`; `template <unsigned N> using W = Number<(N - 4 > 0)>` compared as `int`.
  All levels and targets.
- **Reduced**: `cxx/run/temp.alias.dependent-argument-converted.cpp`; found by Boost.SafeNumerics' test_cast_constexpr.
- **Root cause**: the substitution put the argument's expression where the parameter was named, without the conversion to the
  parameter's type ([temp.arg.nontype]/2), which only an argument with a known value got.
- **Why nothing caught it**: tests gave alias templates arguments of the parameter's type.
- **Fix and test**: the expression is converted, by a node that waits for the type when that is dependent.  The test fails before.
- **Class**: a rule applied to a known value and not to a dependent one.
- **Structure**: a template argument is converted where it is matched with its parameter, whatever it is.

### 2026-12-27 C++: a class template's own member template is not a dependent argument
- **Symptom**: in `template <class T> struct L { template <class... U> struct Box; using type = Bind<Box>; }`, `L<int>::type` was
  `Bind` of the pattern's `Box`, not of `L<int>`'s: a type of its own, so `is_same<L<int>::type, Bind<L<int>::Box>>` was false.
  All levels and targets.
- **Reduced**: `cxx/run/temp.dep.temp.member-template-argument.cpp`; found by Boost.MP11's mp_lambda and Boost.Hana.
- **Root cause**: `Context::is_dependent` of a template argument knew template template parameters only, so `Bind<Box>` was
  made at the definition and never substituted into.
- **Why nothing caught it**: tests passed such members on as `L<T>::template Box`, a dependent name.
- **Fix and test**: a template declared in a templated scope is dependent ([temp.dep.temp]/4).  The test fails before.
- **Class**: a case not known, without a message.
- **Structure**: whether something is dependent follows from its scope for every kind of entity, asked in one place.

### 2026-12-27 C++: the type of a constexpr auto variable of a template is not const
- **Symptom**: in a template, `constexpr auto v = T(1);` gave `decltype(v)` as `T`, so `f(v)` chose `f(T &)` over `f(const T &)`;
  variable templates, static data members and `if constexpr (constexpr auto v = ...)` too.  All levels and targets.
- **Reduced**: `cxx/run/dcl.constexpr.deduced-type-is-const-in-template.cpp`; found by Boost.PFR's destructuring_tie test.
- **Root cause**: the written declaration adds the const after deducing; the instantiation deduces again (`Substitution::deduced`)
  and did not add it.
- **Why nothing caught it**: tests read such variables' values; `const auto` and `constexpr T` were right.
- **Fix and test**: `Substitution::deduced` adds it.  The test fails before.
- **Class**: a rule applied where the syntax is read and not where the instantiation is built.
- **Structure**: one function that makes a variable's type from its deduced type and specifiers, which both use.

### 2026-12-27 C++: `__PRETTY_FUNCTION__` leaves out template arguments
- **Symptom**: an argument of class type was written as nothing (`[p = ]`), the address of a member as the whole object's
  (`&n::fake` for `&fake.a`), a floating-point one as `<expr>`; a program that reads names out of the string got wrong ones.
- **Reduced**: `cxx/run/ext.pretty-function-structural-argument.cpp`; found by Boost.PFR's field name tests.
- **Root cause**: the printer had its own list of argument kinds, older than class-type arguments, and wrote nothing for the others.
- **Why nothing caught it**: no test had such an argument; the mangled names, which are written elsewhere, were right.
- **Fix and test**: it prints values as the diagnostics do, with the way to a subobject.  The expectation is clang's output.
- **Class**: a case not known, without a message.
- **Structure**: one printer of template arguments, for messages, debug information and names.

### 2026-12-27 C++: a class only a reference has named is not assignable
- **Symptom**: `std::is_assignable<X<int> &, X<int>>`, `is_nothrow_assignable` and `is_trivially_assignable` were false when
  nothing had made `X<int>` complete, true after something had; a program chose the wrong overload.  All levels and targets.
- **Reduced**: `cxx/run/sema-assignable-by-reference.cpp`; found by Boost.Histogram's axis tests.
- **Root cause**: the trait completes its argument types, but looked through arrays only, not references; the assignment then
  took an incomplete class for one that is not assignable.
- **Why nothing caught it**: the tests' classes had been used before the trait asked.
- **Fix and test**: the assignment completes its left operand's class, as overload resolution does.  The test fails before.
- **Class**: "not known yet" answered as "no".
- **Structure**: asking whether a class is complete instantiates it, so that no caller has to remember to.

### 2026-12-27 C++: `(x, &T::f)` of overloaded functions is a valid expression
- **Symptom**: SFINAE on `decltype((t.size(), &T::index), 0)` chose the overload for a `T` whose `index` is overloaded or a
  template.  All levels and targets.
- **Reduced**: `cxx/run/sema-comma-overloaded-operand.cpp`; found by Boost.Histogram's detail_detect_test.
- **Root cause**: the written comma resolves an overload set of its operands, the one of an instantiation (`comma_values`) did not.
- **Why nothing caught it**: no test had the operand depend on a template parameter.
- **Fix and test**: `comma_values` resolves both operands without a target.  The test fails before.
- **Class**: a rule applied where the syntax is read and not where the instantiation is built.
- **Structure**: one builder per operator, which both use.

### 2026-12-27 x86-64: a sum reads the slot of the value its result replaces
- **Symptom**: `d3 + d7` was `d11 + d7`: `addsd 56(%rsp)` of another variable's slot.  `-O1` to `-O3`, functions with more doubles
  than registers and a call in a loop.
- **Reduced**: `vcc/reload_replaced_by_sum.c`; found by review, with random programs of 16 doubles.
- **Root cause**: `x64_load_operand_fold_at` took a sum or product that uses the reloaded register, and does not have it as its
  second operand, to have it as its first.  A scalar sum also counts as reading its result's register (the upper lanes stay), so
  a reload of what the sum overwrites was taken for an operand.
- **Why the reload was there**: it puts the register back as the loop's header expects it, and the loop writes it before reading it.
- **Why nothing caught it**: such a reload needs a value that is spilled over the loop's edge and dead in its register behind it; the
  suites have few functions with that many doubles, and `-fvir-check` ends where the records begin.
- **Fix and test**: the fold asks for the register among the operands, as the integer one did.  The test fails without it at `-O1` to `-O3`.
- **Class**: a reader's operand concluded from elimination.
- **Structure**: a record's description tells an operand from a result that keeps some of its register.

### 2026-12-27 x86-64: a 32- or 64-byte vector returned by a call that may throw loses its bytes above 16
- **Symptom**: simdjson's AVX-512 scanner missed every `]` behind the first 16 bytes of a 64-byte block ("parse error" on valid
  JSON).  C++, all levels, AVX and AVX-512.
- **Reduced**: `cxx/run/wide-vector-result-of-throwing-call.cpp`: `D d; return f(*p, g(0x20));` with `g` returning `__m256i`.
- **Root cause**: an invoke's result was moved out of `xmm0` with `x64_mov`, which copies 16 bytes of any vector register.  A
  call's result goes through the allocator's moves, which know the width.
- **Why nothing caught it**: the wide-vector tests' calls stood where nothing had to be cleaned up, so none was an invoke whose
  result needed another register; `-fvir-check` checks which register holds a value, not how much of it a copy takes.
- **Fix and test**: `x64_vir_value_move`, which was made for the allocator's moves, for this one too.  The test fails without it
  at `-O0` to `-O3`.
- **Class**: a value wider than what carries it, cut without a message.
- **Structure**: a register move takes the value, not two registers: `x64_mov` of vector registers has no width to get right.

### 2026-12-27 C++: the name of what is declared in a function template has the template's parameter types
- **Symptom**: `__PRETTY_FUNCTION__` in a lambda or a local class of `ft<char>` was `ft(T)::...`, of a local class with `[T = char]` after
  it; clang's is `ft(char)::...` and nothing.  A closure's implicit constructor had no name, `f()::(lambda)::(const (lambda) &)`
  for `auto f()::(lambda)::(lambda at FILE:LINE:COLUMN)(...)`.  All levels and targets.
- **Reduced**: `cxx/run/source-location-implicit-constructor.cpp`; found with a refusal in Blink's `module_script_loader.cc`.
- **Root cause**: a function around another was spelled as the function itself is, by its declaration.
- **Why nothing caught it**: the tests' enclosing functions had no parameters of a dependent type.
- **Fix and test**: `written_parameters_around` takes the types a specialization's parameters have where the template's differ.
- **Class**: a string that differs from clang's, without a message.
- **Structure**: the two spellings clang has of a function are two functions.

### 2026-12-26 Cleanup code of a coroutine writes over what it still has to drop (Rust)
- **Symptom**: a panic in the destructor of an array's first element, in an `async fn`: the loop over the other elements had its
  counter in the memory of the variable that is dropped after the array, whose destructor then crashed.
- **Reduced**: `test/rust/run/coroutine-unwinds.rs`; found by rustc's own `tests/ui/drop/dynamic-drop-async.rs`.
- **Root cause**: a coroutine shares the memory of blocks that have ended (`FunctionLowering::make_slot`).  The landing pads' code
  is made when the whole body is, where all of that memory counted as free.
- **Why nothing caught it**: the tests of unwinding had no coroutines, and those of coroutines no panic in a destructor.
- **Fix and test**: `finish_unwinding` shares only what the pads' own code makes.  The test failed without it.
- **Class**: code made later than where it runs, by the state of when it is made.
- **Structure**: none asked for.

### 2026-12-26 A trait's function as a value ignores the object's own (Rust)
- **Symptom**: `let f: fn(&(dyn T + 'static)) -> i32 = T::f; f(&x)` ran the trait's body, or an impl for every type, where the type
  of `x` has its own function.
- **Reduced**: `test/rust/run/object-functions-as-values.rs`; found by rustc's own
  `tests/ui/const_prop/dont-propagate-generic-instance.rs`.
- **Root cause**: `CrateLowering::function_symbol` looked for an impl or a body first; only a call by name
  (`FunctionLowering::call_function`) asked whether the function is one of an object's table.
- **Why nothing caught it**: the functions that tests used as values had no body in the trait.
- **Fix and test**: both ask `Program::is_through_table`.  The test failed without it.
- **Class**: one question answered in two places.
- **Structure**: none asked for.

### 2026-12-26 Volatile reads and writes are optimized away (Rust)
- **Symptom**: from -O1 on, a loop on `ptr::read_volatile` read once and never ended, of two `write_volatile`s to an address
  the first was gone, and a read whose value is not used was too.
- **Reduced**: `while read_volatile(p) == 0 {}`; found when the intrinsics that were missing were added.
- **Root cause**: `volatile_load` and `volatile_store` were rows for `Intrinsic::Load` and `Store`, the plain ones: the first
  version of the lowering had no optimizer behind it, and the rows were not looked at again.
- **Why nothing caught it**: a program that runs alone cannot tell; no test looked at the code made for them.
- **Fix and test**: intrinsics of their own, whose loads and stores have VIR's volatile flag (`FunctionLowering::volatile_access`);
  `test/vir-shape/volatile-pointers.rs`, which failed without it.
- **Class**: a promise of the source that the lowering dropped.
- **Structure**: an intrinsic that is lowered as less than it says is a row that names what is left out.

### 2026-12-26 C++: memcpy of a vector in a constant expression keeps its first 8 bytes
- **Symptom**: `__builtin_memcpy(&t, &s, 16)` of `int` vectors {1, 2, 3, 4} gave `t` the lanes 1, 2, 0, 0 in a constant; any vector of
  more than 8 bytes, `_Complex double` and `_Complex long double`; memmove too.  All levels and targets.
- **Reduced**: `cxx/run/constexpr-memcpy-vectors.cpp`; found by review of the copies through `void *`.
- **Root cause**: `Evaluator::copied_bytes` copied everything but classes as a scalar, which holds two words, and the second one is
  only read for the arithmetic types.
- **Why nothing caught it**: the tests of memcpy had integers, classes and arrays of them.
- **Fix and test**: vectors and complex values are copied as classes are, by their bytes (`Evaluator::copy`).  The test has six lane
  types at 8 to 64 bytes, complex values, and scalars of two words.
- **Class**: a value wider than what carries it, cut without a message.
- **Structure**: only what fits a `ConstantValue` is loaded as one.

### 2026-12-26 C++: a constant initializer with memcpy between pointers to void is run at start-up
- **Symptom**: `int early = late; int late = f();`, where `f` copies through two `void *`, gave `early` 0; it is `late`'s value.  The
  same cause refused `constexpr int v = f();`.  All levels and targets.
- **Reduced**: `cxx/run/constexpr-memcpy-contexts.cpp`; found by review of the change that first evaluated such copies.
- **Root cause**: before that change no copy with a pointer that was still `void *` was evaluated, so no such initializer was constant
  ([basic.start.static]/3).  The change left two forms: a class whose trivial copyability nobody had asked for was taken for one that
  is not, and the copied type was always the whole object's, never that of the member, row or base class pointed to.
- **Why nothing caught it**: the first test copied whole objects, and its `static_assert` settled the class for the rest of the file.
- **Fix and test**: the evaluator asks through `Context::is_trivially_copyable`, and `Evaluator::copied_types` looks among the objects
  that begin at the address for those a converted pointer was to.  The test has a class for each context and a copy of each kind of part.
- **Class**: "not known yet" read as "no".
- **Structure**: the evaluator asks for an answer it lacks; its callers do not evaluate again.

### 2026-12-26 x86-64 assembler: `{vex}` drops what only EVEX encodes
- **Symptom**: `{vex} vpmadd52luq %xmm17,%xmm2,%xmm3` was assembled with `%xmm1`; `%xmm3{%k1}` lost its mask and
  `(%rax){1to4}` its broadcast.  The same for the VNNI instructions once they had a VEX form.
- **Reduced**: `vas-obj/x86-err-vex-operands.s`; found by review of the change that added the VNNI forms.
- **Why nothing caught it**: the tests of `{vex}` had operands it takes.
- **Fix and test**: under `{vex}` an operand or mnemonic that needs EVEX is an error, as clang's; the mnemonics whose VEX
  form is had only by `{vex}` are a list of their own.
- **Class**: input cut to what the encoding holds.
- **Structure**: a prefix that picks the encoding asks the same question as the choice without it.

### 2026-12-26 C++: a constexpr local returned by value leaves the result uninitialized
- **Symptom**: `constexpr T made(...); return made;` gave the caller an object of whatever bytes were there.  All levels and targets.
- **Reduced**: `cxx/run/constexpr-local-returned.cpp`; found by Chromium's `ImmutableStringTest.LargeStringAtCompileTimeCopy`.
- **Root cause**: the variable was found to be the function's result object ([class.copy.elision]/1.1), so the `return` copied nothing, but
  `Lowering::constant_local` wrote the value to a frame slot of its own; only `automatic_variable` knew of the elision.
- **Why nothing caught it**: the elision tests had no constexpr locals.
- **Fix and test**: `Lowering::variable_object` places the variable for both.  The program exits with 1 without it.
- **Class**: one decision (where a variable lives) taken in one place and assumed in another.
- **Structure**: one function answers where a variable's object is.

### 2026-12-26 C++: `&object == __start_section` is folded to false
- **Symptom**: a comparison with the address of an array of unknown bound was false at compile time, so a section's first object was not where
  `__start_` said.  All levels and targets.
- **Reduced**: `cxx/run/address-of-array-of-unknown-bound.cpp`; found while writing a test for another fix.
- **Root cause**: two different objects were taken to have different addresses, except two arrays of unknown bound; one such array is enough, as is
  an array of no elements.
- **Why nothing caught it**: the only test compared `__start_` with `__stop_`.
- **Fix and test**: `Evaluator::pointer_comparison`, clang's rule.  The program exits with 1 without it.
- **Class**: a fold whose exception was written for the one case that had been seen.
- **Structure**: none known.

### 2026-12-26 C++: `(f<T>)(t)` in a template finds functions in t's namespace
- **Symptom**: a dependent call whose callee is in parentheses called a better match from the argument's namespace.  All levels and targets.
- **Reduced**: `cxx/run/parenthesized-callee-in-template.cpp` (`better_by_argument`); found by quiche's tests in Chromium, whose symbols were wrong too.
- **Root cause**: [basic.lookup.argdep]/1 applies to an unqualified name only.  The parentheses were gone once the call was dependent, and
  the instantiation searched as for `f<T>(t)`.
- **Why nothing caught it**: outside templates the parentheses were seen; no test had them inside one.
- **Fix and test**: `DependentCallee::ParenthesizedName` on the call, mangled `cp`.  `better_by_argument` gives 2 without it.
- **Class**: what the source said is dropped before its last reader.
- **Structure**: a dependent expression keeps all of its form that a rule of instantiation or mangling reads.

### 2026-12-26 C++: the base's constructor template instead of the class's own
- **Symptom**: with `using Base::Base` and a constructor template of the same form in both classes, `Derived d(x)` called the base's from the
  second time on, or where the one argument is of class type.  All levels and targets.
- **Reduced**: `cxx/run/inherited-constructor-or-own-template.cpp`; found by Chromium's `sequence_bound_unittest`.
- **Root cause**: a shortcut skips the templates when a function that is no template matches exactly.  An inherited specialization of an earlier
  pass counted as such a function.
- **Why nothing caught it**: tests had constructors inherited or of their own, not both of one form.
- **Fix and test**: `consider_constructors` leaves inherited specializations out of the shortcut.  The test exits with 1 without it.
- **Class**: a shortcut that decides by a list which holds more than its rule is about.
- **Structure**: an inherited constructor's specialization is of its own kind, so that no reader of a class's functions takes it for a declared one.

### 2026-12-26 C on arm64: `__builtin_ms_va_copy` copies the target's own va_list
- **Symptom**: `char *to; __builtin_ms_va_copy(to, from);` for arm64 Linux copied 32 bytes, over the stack beside `to`; `__builtin_va_arg` of
  such a list read a `struct __va_list`.
- **Reduced**: `diag/c-ms-va-list-arm64.c`; found by review of the change that declared `__builtin_ms_va_list` there.
- **Root cause**: `cc::valist_is_ms` is false for any target but x86-64, so the code generator took the size of the target's `va_list`.
- **Why nothing caught it**: `vtest builtin-consistency` compiles the call for arm64 and does not run it; the assembly read by hand was of a
  copy that the optimizer had removed.
- **Fix and test**: the `__builtin_ms_va_*` builtins are an error for arm64 (#1942).  The test fails without it.
- **Class**: a builtin accepted for a target whose code generation does not know its type.
- **Structure**: none asked for.

### 2026-12-26 An inherited constructor leaves a virtual base to its default constructor
- **Symptom**: `struct B { using A::A; }; struct V : virtual B { using B::B; }; struct D : V { using V::V; };`: `D(3)` initialized `B` by
  `B()`, not with 3; with no `B()` it was an error, and so was a constructor inherited through two classes with the same virtual base.
- **Reduced**: `cxx/run/class.inhctor.init-through-virtual-base.cpp`; found through a row of the list of examples `vtest cxx-spec` gets wrong.
- **Root cause**: `define_inherited` initialized the direct base class only; the constructor of a class between leaves its virtual base
  class to the most derived object ([class.base.init]/13).
- **Why nothing caught it**: the tests inherited from virtual bases directly.
- **Fix and test**: `subobject_constructors`, every base class subobject that the constructor is inherited through.  The test fails without it.
- **Class**: a rule for "each base class subobject" applied to the direct ones.
- **Structure**: none asked for.

### 2026-12-26 C: a long floating constant loses its last digits and its exponent
- **Symptom**: `2.47...e-324` with 768 digits is `2.47`, at every level and target; no
  diagnostic.  Found in GCC's `gcc.dg/float-exact-1.c`, which stood in a skip table as a
  test that fails, without a reason.
- **Reduced**: `double d = 1.` and 300 zeros and `e-300;` is `1.0`.
- **Root cause**: the constant was copied into a buffer of 256 characters for `strtod`
  and cut to fit, for the parsers of the wider types too, which need no copy.
- **Why nothing caught it**: no other test has a constant that long.  The C++ front end
  had a limit too (512), and said that it did not analyse a longer one.
- **Fix and test**: no limit in either; `test/vcc/float-constant-long.c`,
  `test/cxx/run/lex.fcon-long-literal.cpp` (exit status 1, and an error, without it).
- **Class**: input cut to a fixed size.
- **Structure**: a copy into a fixed buffer that does not fit is an error, never shorter.

### 2026-12-26 x86-64 assembler: Intel syntax's "size ptr" dropped; x87 pops and VEX operands
- **Symptom**: `.intel_syntax`: `fld dword ptr [rax]` loaded 8 bytes and `fstp dword ptr [rax]` stored 8; `cvtsi2sd xmm0, qword ptr
  [rax]` read 4; `vcvtpd2ps xmm0, ymmword ptr [rax]` was the 128-bit form; `mov ecx, [rax][rbx*4]` read address 0; `fsub`/`fdiv`
  to a register other than `st`, and `fsubp`/`fdivp`, were the reversed instruction.  AT&T: `faddp %st(3),%st` and its like took
  `%st(0)`; `vptest %xmm1,%xmm2,%xmm3` and other two-operand VEX instructions took a third operand, which is an invalid
  instruction at run time.  A word before a bracket was dropped (`lgdt fword ptr [rax]` read at a symbol `fword`), and
  `[(rax)]` was address 0.  Either syntax: `foo@GOTPCREL+4(%rip)` got a relocation the linker may relax.
- **Reduced**: `__asm__(".intel_syntax noprefix\n fstp dword ptr [%0]\n .att_syntax" :: "r"(p));`
- **Root cause**: the Intel parser turns its operands into AT&T's, where the width of memory is in the mnemonic.  It added a
  suffix only where no register was written, and only b, w, l and q; elsewhere the width was read and forgotten.
- **Why nothing caught it**: the one `vas-obj` test of Intel syntax has integer instructions; clang's Intel output was never
  compared.  Of its files for 300 programs at four settings a quarter assembled, now four fifths, all but one byte for byte (a
  jump that clang leaves long).
- **Fix and test**: `src/arch/x64/as/intel-memory-width.cpp`: the width written becomes the suffix or is checked against the one
  the mnemonic and the registers give.  `vas-obj/x86-intel-operands.s` (the assembler before it refuses 20 of its lines and
  encodes others wrongly), `vas/x86-refused-intel.s`.  Against `llvm-mc` on 86,000 Intel lines: 25,562 were taken by vcc
  alone, now 22, none with a wrong meaning.
- **Class**: a value's representation known only to some of its readers.
- **Structure**: the same as the entry below: rows that state each operand's class and width.

### 2026-12-26 x86-64 assembler: a register of another class or width taken by its number
- **Symptom**: in `.s` files and inline asm.  Lines clang refuses were encoded with the register's number: `movl %xmm0,%eax` as
  `movl %eax,%eax`, `addl %rax,%eax` as `addl %eax,%eax`.  Valid lines were encoded as another instruction: `movsw %ax,%eax`,
  `movsb (%rbx),%eax` and `movsl %eax,%rax` as string instructions, `pmovmskb %mm1,%eax` and `pextrw`/`pinsrw` with an mm
  register as their xmm forms, `imulb %sil` and `cmpxchgb %al,%sil` as `%dh`, `xchgl %eax,%eax` as a nop (which does not clear
  the upper half of `%rax`), `lodsb %gs:(%rsi)` without its segment, `sldt %ax` and `smsw %rax` at another width.
- **Reduced**: `__asm__("movsw %w1, %k0" : "=r"(y) : "r"(x));`
- **Root cause**: the encoders read `reg` of an operand and assumed its class and size from the mnemonic; each form had to ask
  for itself, and most did not.  A name both a string instruction and a sign extension has was decided without its operands.
- **Why nothing caught it**: `vas-obj` compares valid files, and none had these forms; compilers do not emit them.  Nothing gave
  the assembler lines that are wrong.
- **Fix and test**: the operand checks in `src/arch/x64/as/`; `vas/x86-refused.s` (120 of its lines were taken before) and
  `vas-obj/x86-register-forms.s` (the assembler before it fails on it).  Measured against `llvm-mc` on 2.2 million generated
  and mutated lines: of about 68,000 that only vcc took, the branches without `*` are left, which GNU as takes, and the
  `vcvtpd2ps (%rbx),%xmm1` family, whose memory operand has no width.
- **Class**: a value's representation known only to some of its readers.
- **Structure**: instruction rows that name each operand's class and width, as `vexforms.h` does for EVEX, matched in one place.

### 2026-12-26 Volatile accesses are dropped: discarded reads, record copies
- **Symptom**: `volatile S *p; p->n;` makes no load; nor do `(void)v;`, `k, v;`, `k ? v : w;`, `for (;; v)`, in C++ at every level.
  In C, `*p;` of a volatile record or `_Complex` makes none, nor in `c ? *p : *q;`, `c, *p;` and `({ *p; });`; `x = *p;` none
  where nothing reads `x`; `S a = *p, b = *p;` reads once and `*p = a; *p = b;` stores once.
  `return *s = 5;` on a volatile `__int128`, `_BitInt`, `_Complex` or `long double` gives what the object holds
  afterwards, and `(*s)++` reads it twice; `(struct P)*s;` reads nothing.
  The initializer of a volatile local is dropped when nothing reads it: zeros, arrays, strings, in C and C++.
- **Reduced**: `volatile/discarded.{cpp,c}`.  Found by a review of another change.
- **Root cause**: C++ applied [expr.context]/2 to an expression statement that is a name or an indirection, not to the other forms,
  nor to a cast to `void`, a comma's right operand or a `for`'s increment; a comma's left operand was read whatever its form, so
  `v = i, k` read `v` again.  C's walker dropped the address of an object it had not copied, asked for a volatile right side of an
  assignment alone, and a volatile copy of other than 16 bytes was a `memcpy`, which had no volatile bit.
- **Why nothing caught it**: the `volatile` suite had one discarded read, `*p;`.
- **Fix and test**: the commit that adds this entry; one rule, `ExpressionRules::discarded`, for all four places; a copy says
  which of its sides is volatile (`WalkVolatileCopy`), and a `memcpy` of VIR has a volatile bit.  A volatile local is made by
  plain stores and written once more by volatile ones, so a `memset` needs none.  The suite counts x86-64 and
  `-O0` too.
- **Class**: a rule of the standard written for its usual case; an access that lost its volatile bit.
- **Structure**: none known.

### 2026-12-26 A tied asm input that is a struct or an __int128: its address in the register
- **Symptom**: C, every level, both targets: an input `"0"(x)` where `x` is a struct or union of up to 8 bytes gives the asm
  its address.  So does an `__int128` tied to a `long`.  On arm64 an `__int128` tied to an `__int128` is loaded into a pair of
  its own, not the output's.  `asm goto` stored the slot's address into a struct output, and `"X"` or `"g"` of a struct value
  (a compound literal) stored its address into the operand's memory.
- **Reduced**: `struct S { int a, b; } i = {5, -6}, o; __asm__("" : "=r"(o) : "0"(i));`
- **Root cause**: the walker's value of a record or an `__int128` is its address.  The untied `"r"` input loaded from it; the
  tied input returned before that code and used a helper written for vectors and scalars.  The register pairs were given out
  per operand, and no operand said that it was tied.
- **Why nothing caught it**: `vtest asm-random` ties only integer variables, and no test of ours tied a struct or an `__int128`; C++, which has its own lowering, was right.
- **Fix and test**: `asm_register_value` for both kinds of input, `AsmPlan::tied`; `vcc/asm-tied-values.c`, also as
  `cxx/run/asm-tied-values.cpp`.  It exits with 1 on the compiler before it.
- **Class**: a value's representation known only to some of its readers.
- **Structure**: a type for "address of the value's bytes" that does not convert to a register's value.

### 2026-12-26 x86-64: a record's padding eightbyte, a union of long double and integers
- **Symptom**: a call between an object of vcc's and one of clang's reads garbage; `struct { int : 5; long a; }` through `...` in C++
  also between vcc's own, past the fourth or so; every level.
- **Reduced**: `struct { int : 5; long a; }` (clang: one register, or the second word of its place on the stack; C gave the padding a
  register too, as GCC does, C++ read the first word), C++: `union { long double a; long b[2]; }` (two general registers, vcc memory).
- **Root cause**: VIR's group had no way to say that its only piece is the second word; C++ put any other member beside a long double
  in memory, where INTEGER wins over X87.  `union { struct { int : 5; long a; } q; long double k; }` is X87 and
  INTEGER: in memory as an argument, but clang and GCC return it in `rax` and `rdx`.
- **Why nothing caught it**: the abi suites build both sides with vcc, and have no unnamed bit-field alone in an eightbyte.
- **Fix and test**: the commit that adds this entry; `asm-shape/x86-eightbyte-classes.{c,cpp}`, `cxx/run/x86-eightbyte-classes.cpp`,
  `vcc/padding_eightbyte.c`.
- **Class**: a piece's place taken from its number.
- **Structure**: two classifiers for one ABI, C's and C++'s.

### 2026-12-26 C++: a packed class with a virtual base aligned as a pointer
- **Symptom**: `struct __attribute__((packed)) P : virtual V { char c; };` has size 16 and alignment 8, clang 10 and 1; every level.
- **Reduced**: `cxx/run/packed-dynamic-class.cpp`.
- **Root cause**: `packed` was asked of members, not of the virtual table pointer; the refusal of a packed class with virtual
  functions did not ask for virtual bases.
- **Why nothing caught it**: sizes were compared only for classes without virtual bases.
- **Fix and test**: the commit that adds this entry; the test's output differs without it.
- **Class**: a refusal narrower than what is not handled.
- **Structure**: none known.

### 2026-12-26 C++: a class with an _Atomic member keeps its tail padding
- **Symptom**: `struct B { double d; _Atomic(char) c; }; struct T : B { char e; };` has `e` at 16 and size 24, clang 9 and 16: memory
  shared with code of clang's is read at other offsets; every level, x86-64 and arm64.
- **Reduced**: `cxx/run/atomic-member-tail-padding.cpp`.  Found by the review of #1690.
- **Root cause**: whether a class is a POD of C++03's, which keeps its tail padding, asked the type inside `_Atomic`; clang counts an
  `_Atomic` type as none.
- **Why nothing caught it**: `std::atomic` has constructors, so its class is no POD either way.
- **Fix and test**: the commit that adds this entry; the test's output differs without it.
- **Class**: a type asked about where the `_Atomic` type itself was meant.
- **Structure**: none known.

### 2026-12-26 x86-64: unions with a vector, unnamed bit-fields: classes merged otherwise than clang's
- **Symptom**: a call between an object of vcc's and one of clang's reads garbage, every level.
- **Reduced**: C: `union { float a; __m128 b; }` (clang: one xmm register, vcc memory), `struct { float a; int : 5; float b; }` (the
  bit-field gave INTEGER); C and C++ at x86-64-v4: `union { __m256 a; float b __attribute__((aligned(64))); }` (one zmm register).
- **Root cause**: C took a 16-byte vector only where no class was yet, instead of merging; an unnamed bit-field was asked for its
  width, not its name; padding at the end of a wide union ended its register.
- **Why nothing caught it**: the abi suites build both sides with vcc.
- **Fix and test**: the commit that adds this entry; `asm-shape/x86-union-classes.{c,cpp}`, `vcc/vector_records_variadic.c`.
- **Class**: a merge written as a test for its usual case.
- **Structure**: two classifiers for one ABI, C's and C++'s.

### 2026-12-26 x86-64: records whose class is clang's choice, in another place than clang's
- **Symptom**: a call between an object of vcc's and one of clang's reads garbage or crashes, every level.
- **Reduced**: C: `struct S { int b; int z[]; }; int f(struct S s, int k) { return k; }` (clang: `edi`, vcc read `esi`); an
  `_Atomic(_Complex long double)` result; with `-march=x86-64-v3` an `_Atomic` record of one 256-bit vector.  C++ with
  `-march=x86-64-v3`: `struct { int z[0]; v4 a; }` (memory in clang), `union { v4 a; double b[4]; }` (`ymm0`); an argument or
  result that is an `_Atomic` vector (in a register).
- **Root cause**: three rules of clang's.  A record that ends in a flexible array member is MEMORY.  One of over 16 bytes is in a
  register only if each of its members is as large as it, or it is a union; an array of several elements in it gives no class.
  `_Atomic` of a vector is passed as the vector, one of a record or `_Complex` is MEMORY.  C had the second, not the others.
  Behind an ellipsis a class that is one 256- or 512-bit vector is in memory: `PassingRules::unnamed` said so and nothing had
  called it since the first C++ analysis went, so `struct { v4 a; }` through `...` was read back as its first 8 bytes.
- **Why nothing caught it**: the abi suites build both sides with vcc.
- **Fix and test**: the commits of #1690; `asm-shape/x86-record-classes.{c,cpp}`,
  `cxx/run/wide-vector-arguments-v3.cpp`, `diag/sema-atomic-vector-arguments-not-yet.cpp`.  By hand some 60 types were compared
  with clang's code at x86-64, v3 and v4, and run with clang on either side.
- **Class**: an ABI rule of clang's that the psABI does not state.
- **Structure**: two classifiers for one ABI, C's and C++'s.

### 2026-12-25 x86-64: a record with an _Atomic member passed in registers
- **Symptom**: a call between an object of vcc's and one of clang's reads garbage or crashes, C and C++, every level.
- **Reduced**: `struct S { _Atomic(int) a; long t; }; long f(struct S s) { return s.t; }`: clang reads `16(%rsp)`.
- **Root cause**: both classifiers looked through `_Atomic` at a member's value; the psABI has no class for it and clang
  gives MEMORY.  C also passed a whole `_Atomic(struct P)` in registers.
- **Why nothing caught it**: the abi suites build both sides with vcc; no test had an atomic member.
- **Fix and test**: the commit that adds this entry; `asm-shape/x86-atomic-member-in-memory.{c,cpp}` pins the convention,
  `abi/atomic_records` and `cxx/abi/atomic_records` were linked by hand with clang's halves in every combination.
- **Class**: an ABI rule of clang's that the psABI does not state.
- **Structure**: two classifiers for one ABI, C's and C++'s.

### 2026-12-26 A goto out of a conditional operand leaves its temporaries undestroyed
- **Symptom**: `c ? f(X(), ({ if (n) goto out; 1; })) : 0`, `c && f(...)`: `X()` was not destroyed when the goto was taken; every
  level and target.  Found by the review of PR 1694.
- **Reduced**: `cxx/run/sema-goto-out-of-conditional-operand.cpp`.
- **Root cause**: whether an operand's temporaries were made is a flag stored at the operand's end, which the goto never reaches; its own
  path read the flag before anything had stored it.
- **Why nothing caught it**: no test left a conditional operand by a goto with a temporary alive.
- **Fix and test**: the flags are stored on the goto's path too.  The test's output differs without it.
- **Class**: a fact recorded at the end of a region that has another way out.
- **Structure**: "what is alive is one list", in the table above.

### 2026-12-25 C++23: the temporaries of a for-range-initializer end before the loop
- **Symptom**: `for (auto &c : range(X()))`, where `range` returns something that refers to its argument, read a destroyed object in
  C++23 and later; every level and target.
- **Reduced**: `cxx/run/sema-range-for-temporaries.cpp`.
- **Root cause**: P2718R0 ([class.temporary]/7) was not implemented, though `__cpp_range_based_for` had its value.
- **Why nothing caught it**: the values of the feature macros are clang's, and no test compares them with what is implemented.
- **Fix and test**: the range's variable keeps every temporary of its initializer, in lowering and in the constant evaluator; not a
  parameter object.  The test's output differs without it.
- **Class**: a feature that is advertised and not implemented.
- **Structure**: none known.

### 2026-12-25 The temporaries of a default member initializer's list end before the constructor's body
- **Symptom**: with `H h = {'a'};`, `H` an aggregate with a reference member, the body of a constructor the user wrote read a destroyed
  temporary; every level and target.
- **Reduced**: `cxx/run/sema-default-member-initializer-temporaries.cpp`; found by the review of PR 1685, whose refusal of the form hid it.
- **Root cause**: each member's initialization ended its temporaries as a full-expression, as a mem-initializer's does.  clang and GCC
  keep those of a default member initializer's own list, and of the default member initializers of what any list of a member lacks
  (`a{}`), until the constructor is left.
- **Why nothing caught it**: the front end refused the program.
- **Fix and test**: they are extended, in lowering and in the constant evaluator.  The test's output differs without it.
- **Class**: a rule stated for one of two sources of an initializer and applied to both.
- **Structure**: none known.

### 2026-12-25 The temporaries of `T({x})` live too long
- **Symptom**: `H h({'a'});` and `H h = H({'a'});` of an aggregate with a reference member destroyed the temporary at the end of `h`'s scope,
  not of the declaration; every level and target.
- **Reduced**: `cxx/run/sema-parenthesized-list-temporaries.cpp`; found by the review of PR 1685 (as a constant that clang refuses).
- **Root cause**: the copy that the constructor's parameter stands for was left out, and `T({x})` was made as if it were `T{x}`; the lifetime
  rules of the parameter ([class.temporary]/6.9) went with it.
- **Why nothing caught it**: no test had a temporary with a destructor in such a list; GCC does the same.
- **Fix and test**: the aggregate is marked as one of parentheses, which extends nothing.  The test's output differs without it.
- **Class**: a step that is elided takes with it a rule that is not.
- **Structure**: none known.

### 2026-12-25 C++: a virtual table without what its implicit virtual destructor destroys
- **Symptom**: a link error, `undefined symbol` of the destructor of a class template's member (a `std::map` in the Vulkan
  validation layers), every level and target.
- **Reduced**: `cxx/run/virtual-table-inline-key-function.cpp`: a class with an implicit virtual destructor, a constructor
  defined elsewhere, and its key function defined here.
- **Root cause**: 1677 told apart objects that are made and objects that are destroyed; the definition of a key function
  counted as "made" alone, though the virtual table it emits names the virtual destructor, which is then defined.
- **Why nothing caught it**: the tests that define a key function define the constructor in the same file, which marks the
  subobjects itself.
- **Fix and test**: the commit that adds this entry; the test does not link without it.
- **Class**: a use split in two kinds with one of the users given the wrong one.
- **Structure**: none; each user of `ObjectUse` was read again.

### 2026-12-25 C++: a virtual table without the functions of a base made by a defaulted constructor
- **Symptom**: a link error, `undefined symbol` of a virtual member function of a class template (SwiftShader's
  `OptionValueBase<HelpPrinter>::compare`), every level and target.
- **Reduced**: `cxx/run/virtual-table-defaulted-constructor.cpp`: `struct Holder { Value<N> held; };`, where `Value` has
  `Value() = default;`, `Value(int)` and a base with a virtual function.
- **Root cause**: what is constructed was marked in two walks: a class that declares a constructor stops the walk over
  subobjects, since that constructor marks its own; that its defaulted one is used was marked only for the class itself,
  not for a member or base of one with an implicit constructor.
- **Why nothing caught it**: the incremental build of Chromium kept an object file of an older compiler; the tests had the
  two constructors only in a class that is made by itself.
- **Fix and test**: the commit that adds this entry; the test does not link without it.
- **Class**: two walks over the same structure that disagree on who goes on.
- **Structure**: one walk follows the constructors that are used; done for defaulted ones.

### 2026-12-25 memcpy between whole arrays copies their first element alone in a constant expression (sema)
- **Symptom**: `__builtin_memcpy(&b, &a, sizeof a)` of `int a[4]` gave `b` the values 1, 2, 0, 0 for 1, 2, 3, 4 in a constant; the
  same function called at run time was right.  Every level and target.  Found by clang's `SemaCXX/constexpr-string.cpp`.
- **Reduced**: `constexpr int f() { int a[4] = {1, 2, 3, 4}, b[4] = {}; __builtin_memcpy(&b, &a, sizeof a); return b[3]; }`,
  `constexpr int c = f();`.
- **Root cause**: the evaluator copied one object of the type pointed to at a time, as a class or as a scalar; an array was taken for a
  scalar, and one load of 64 bits was all that moved.
- **Why nothing caught it**: the tests copied through pointers to elements, never through a pointer to the array.
- **Fix and test**: `Evaluator::copied_bytes` copies the innermost elements.  `cxx/run/sema-constant-memory-copies.cpp`, whose first
  number was 1200 without the fix.
- **Class**: a type asked about where the type inside it was meant.
- **Structure**: a load of a type without a representation is an internal error, not a copy of the bits.

### 2026-12-25 A constant object's _Atomic member reads as unsigned, or as another format (sema)
- **Symptom**: a constant made from an `_Atomic(int)` member of value -1 was 4294967295 where a wider type was asked for, and an
  `_Atomic(float)` one was no number near its own; every level and target.  Read at run time they were right.  Found by clang's
  `SemaCXX/constant-expression-cxx11.cpp` (PR16056).
- **Reduced**: `struct T { _Atomic(int) v; constexpr T(int x) : v(x) {} }; constexpr T t{-1}; constexpr long r = t.v;`.
- **Root cause**: the evaluator's loads and stores asked `Type::representation()` of the `_Atomic` type itself, which has none, and took
  that for "the bits as they are".  A whole `_Atomic` variable is read by another way, which asked the type inside.
- **Why nothing caught it**: the tests of `_Atomic` in constants had variables, and values that are not negative.
- **Fix and test**: `load_bytes` and `store` take the type inside.  `cxx/run/sema-constexpr-atomic-members.cpp`, whose static assertion
  fails without the fix.
- **Class**: a type asked about where the type inside it was meant.
- **Structure**: a load of a type without a representation is an internal error, not a copy of the bits.

### 2026-12-25 A new array given a string literal is zeros in a constant expression (sema)
- **Symptom**: a constant made through `new char[5]{"fox"}` was 0 at every level and target; the same function called at run time was
  right.  Found by clang's `SemaCXX/constant-expression-cxx2a.cpp`, whose static assertions of it failed.
- **Reduced**: `constexpr char f(int i) { char *p = new char[5]{"fox"}; char r = p[i]; delete[] p; return r; }`,
  `constexpr char c = f(1);`.
- **Root cause**: evaluation gave each clause of the list to one element.  A string literal initializes as many as it has characters:
  lowering knew it, the evaluator did not, and the store of an array into a `char` said nothing.
- **Why nothing caught it**: the tests of `new` with a string ran the program; none asked for a constant.
- **Fix and test**: `Evaluator::allocate` advances by the bytes a clause initializes.  `cxx/run/sema-constexpr-new-and-temporaries.cpp`,
  which prints zeros without the fix.
- **Class**: two readers of one tree that disagree on its form.
- **Structure**: evaluation and lowering ask one function which elements a clause of a new-initializer is for.

### 2026-12-25 A mem-initializer's temporaries live until the constructor returns in a constant expression (sema)
- **Symptom**: a constant object whose constructor's mem-initializers make temporaries with destructors had their effects in the wrong
  order; run-time code was right.
- **Reduced**: `struct B { A &&d; A e; constexpr B(Log &l) : d(ref(A(l, 'd'))), e(l, 'e') {} };`, with `A` logging its construction and
  its destruction: `ded` for `dde`.
- **Root cause**: only a statement's end destroyed temporaries in the evaluator; [class.base.init]/7 makes each mem-initializer a
  full-expression of its own.
- **Why nothing caught it**: as above; the order is seen only through a temporary's destructor.
- **Fix and test**: `default_members` and `initialize_members` end the full-expression.  The same test, which prints `acdedb` for
  `acddeb` without the fix.
- **Class**: a rule of the language that evaluation and lowering each implement.
- **Structure**: the ends of full-expressions are in the tree, not found by each reader.

### 2026-12-25 C++: a base's constructor gets the address of its `trivial_abi` default argument
- **Symptom**: a crash far from the cause: `headless_shell` read an `aura::Window` at the address of the caller's temporary.
  Every level and target, only where the constructor is defined in another unit.
- **Reduced**: `asm-shape/x86-trivial-abi-default-argument.cpp`: `struct Base : Takes<0> { Base(); };`, whose default
  constructor has a parameter of a class template with `trivial_abi` and a default argument (Chromium's `std::unique_ptr`).
- **Root cause**: how a class is passed is settled by the function that asks (`prepare_calls`), and the default constructor
  of a base or member is taken without the overload resolution that asks.  Until it is settled the class says what its
  copies say, that it is passed by address: a wrong answer, not a missing one.
- **Why nothing caught it**: in a unit that also defines the constructor, the definition settles the class before lowering;
  the run tests are one unit, and the vcpkg ports' libc++ has no `trivial_abi` pointers.
- **Fix and test**: the commit that adds this entry; the test's `Base` and `Member` pass an address without it.
- **Class**: a default that is a valid answer.
- **Structure**: a class with `trivial_abi` whose passing is not settled has no answer, which lowering refuses; done here.
  An answer that can be missing was itself read wrongly: `catch (T)` without a name took "no answer" for trivial and made
  no copy (seen in review, not landed).  It asked how `T` is passed where the question was whether to copy it.

### 2026-12-25 `#pragma pack(K)`: a macro as an operand is no operand
- **Symptom**: a struct between `#pragma pack(push, K)` or `_Pragma("pack(K)")`, `K` a macro, had its natural layout; C and
  C++, every level and target, without a message.  In C, `#pragma redefine_extname` was ignored: the function kept its name.
- **Reduced**: `vcc/pragma-macro-operands.c`, `cxx/run/pragma-macro-operands.cpp`, `vcc/pragma-redefine-extname.c`; found by
  Chromium's link, which has compiler-rt's `atomic.c`.
- **Root cause**: the preprocessor hands a pragma on as its source text, and the front ends' readers of it take words they
  do not know for a pragma that asks for nothing.
- **Why nothing caught it**: the tests write numbers; an operand that is not understood gives no diagnostic.
- **Fix and test**: the preprocessor expands the operands of the pragmas whose handlers in clang do, except for `-E`; the
  tests print the sizes, 8 instead of 6 and 5 without the fix.
- **Class**: input that is ignored instead of refused.
- **Structure**: a pragma that changes layout or symbols reports the operand it does not understand.

### 2026-12-25 A default member initializer lost when a member template is used in its own class
- **Symptom**: a member of a specialization of a member template was left uninitialized, its default member initializer
  forgotten; sema, every level and target.  With a union or a const member the constructor was refused instead.
- **Reduced**: `struct I { template <int k> struct B { int v = 5 + k; }; B<1> c; };`: `I().c.v` is whatever was there.
- **Root cause**: `B<1>` is defined while `I` is not complete, before `B`'s initializers are analysed.  The instance copied
  the initializers its template had at that moment, and "none analysed yet" was read as "none written".
- **Why nothing caught it**: the tests' member templates are used after their class, or in a class template, whose members
  are instantiated when all of it is known.  Found in Chromium's `InvalidationSet`, where the member is a union and the
  constructor was refused.
- **Fix and test**: an instance keeps that an initializer is written, and has its template's until its own is made
  (`DataMember::default_initializer`); `cxx/run/default-initializer-of-member-template-in-its-class.cpp`, which fails without
  it.
- **Class**: new: a part of the program that waits is taken for one that is not there.
- **Structure**: "written, not yet analysed" and "not written" are different answers of one question; no reader can get the
  second for the first.

### 2026-12-25 An operator declared after a template is called by its signature
- **Symptom**: a function template whose return type, alias or constraint has an operator of dependent operands
  (`decltype(o << t)`) chose, for a pointer, an operator that is only visible where the template is named: another
  overload, another type and another function's symbol; sema, every level and target.
- **Reduced**: `long operator<<(S &, const void *); template <class T> auto f(S &o, T t) -> decltype(o << t); char
  operator<<(S &, const void *);` in a namespace that calls `f(o, p)`: `char`, clang has `long`.
- **Root cause**: the unqualified lookup of a dependent operator was made from the scope of the use.  A body's was cut off at
  the template's definition, by a place kept with the function; a signature, an alias, a class and a concept had no such
  place, and nothing said that it was missing.
- **Why nothing caught it**: `cxx-run` and `cxx-libcxx` have such operators in bodies.  Chromium's Abseil has one in an alias
  template, and there a constraint failed.
- **Fix and test**: the expression keeps where its template wrote it (`Expression::operator_lookup_point`);
  `cxx/run/temp.dep.candidate-operator-where-written.cpp`, which fails without it.
- **Class**: new: the front end chooses another entity than the program names.
- **Structure**: a dependent name carries its lookup, or the place of it, from the definition; the instantiation has no
  scope to look in by mistake.

### 2026-12-25 `T{}` calls an inherited initializer-list constructor
- **Symptom**: `T{}`, `T x = {}` and an argument `{}` of a class that inherits its base's constructors called the base's
  `std::initializer_list` constructor with an empty list, not `T`'s default constructor; sema, every level and target.
- **Reduced**: `struct B { B(); B(std::initializer_list<int>); }; struct D : B { using B::B; }; D d{};`: clang calls `B()`.
- **Root cause**: [dcl.init.list]/3.4 asks whether the class has a default constructor; the question was answered from the
  constructors it declares, and an implicit one beside inherited ones was not among them.
- **Why nothing caught it**: the tests of the rule declare the default constructor, or inherit no list constructor.  Seen in
  Chromium as a map whose `{}` was refused for its element type.
- **Fix and test**: the question counts the implicit constructor; `cxx/run/list-initialized-heir-of-list-constructor.cpp`,
  which fails without it.
- **Class**: new: the front end chooses another entity than the program names.
- **Structure**: whether a class has a default constructor is one question of the class, asked nowhere through a list of
  declarations.

### 2026-12-25 A coroutine destroyed inside an object being made leaks its parts
- **Symptom**: `destroy()` of a coroutine suspended between two elements of an aggregate, an array, a braced list, a
  lambda's captures or a `new T[2]{...}` did not call the destructors of the elements already made; sema, at every
  level and target, with and without exceptions.
- **Reduced**: `Task f() { T a[2] = {T(1), T(co_await x)}; }`, destroyed at the `co_await`: `~T` never ran.
- **Root cause**: the parts of an object not whole yet are recorded for unwinding only, and the destroy path skipped
  such entries; without exceptions they were not recorded at all.  An exception was assumed to be the only way out of
  the middle of an initialization.
- **Why nothing caught it**: `cxx-run`'s coroutine tests were destroyed at a statement of their own, never inside an
  initializer.  Found by the review of #1649.
- **Fix and test**: `Lowering::guards_parts`, `destroy_live`'s `suspended`;
  `cxx/run/dcl.fct.def.coroutine-destroyed-inside{,-exceptions}`, which expect clang's output.
- **Class**: a new one: a way out of a region that the list of live objects does not know.
- **Structure**: one list of what is alive, recorded whatever the ways out are; each way out names what it skips.

### 2026-12-25 A virtual base on top of a member's empty base of the same type (sema)
- **Symptom**: found in review: two subobjects of one type at one address, and `sizeof(X)` 32 where clang and GCC have 64:
  another layout than an object file of theirs has.
- **Reduced**: `struct alignas(16) E {}; struct F : E {}; struct G : E, F {}; struct H : virtual G {}; struct X : H {
  F m; };`
- **Root cause**: a member's empty subobjects were recorded only when the class has overlapping members, on the
  assumption that nothing else can be placed at a member's offset; a virtual base, placed after the members, can.
- **Why nothing caught it**: no layout test had an empty virtual base and a member with the same empty class in it.
- **Fix and test**: `ClassLayout` records them when the class has virtual bases too;
  `cxx/run/empty-member-beside-virtual-base.cpp` fails without it.  81 random hierarchies have clang's layout.
- **Class**: as the entry below, an empty subobject not recorded where it matters.
- **Structure**: record every empty subobject always, and leave out by the ABI's rule in one place, not by who may ask.

### 2026-12-25 An empty member one byte too far behind a base's virtual empty base (sema)
- **Symptom**: found in review: `offsetof(D, e)` was 9, clang's 8: another layout than an object file of clang's has.
- **Reduced**: `struct E1 {}; struct A : virtual E1 { [[no_unique_address]] E1 m; }; struct B : virtual A {}; struct C {
  [[no_unique_address]] B b; }; struct D : C { E1 e; };`
- **Root cause**: every empty subobject of a component was recorded as taken.  clang records those of a component that is not
  itself empty or potentially overlapping only below the size of the class's largest empty subobject.
- **Why nothing caught it**: no layout test has an empty subobject past the first byte of a base and a member of its type after it.
- **Fix and test**: `ClassLayout::record_empty`, `Class::largest_empty`.
  `cxx/run/class.mem-empty-subobject-past-the-largest.cpp` fails without it.
- **Class**: a layout rule of clang's that the ABI's text does not have.
- **Structure**: none known; random class layouts compared with clang's by hand would have found it.

### 2026-12-25 Rust: a `let`'s variable is not dropped if a temporary's destructor panics
- **Symptom**: a destructor does not run, for a program that catches the panic; every level and target.
- **Reduced**: `let (_x, _) = (Loud(1), Loud(2));` where dropping `Loud(2)` panics: `_x` leaked.
- **Root cause**: the variables were given to the block after the statement's temporaries were dropped,
  so the way out of a panic in between knew neither owner.
- **Why nothing caught it**: the tests of unwinding panic in a call, not in the drop at a `let`'s end.
  rustc's `drop/dynamic-drop.rs` does.
- **Fix and test**: `FunctionLowering::lower_let`.  `rust/run/small-syntax.rs`, which fails without the fix.
- **Class**: a new one: a value has no owner for a while.
- **Structure**: a value's old owner gives it up in the call that names the new one.

### 2026-12-25 Rust: `==` of two wide raw pointers calls itself
- **Symptom**: the stack overflows.  Rust only, found by a program with regex and Rust 1.97's library; every
  level and target.
- **Reduced**: `p == q` or `p < q` of a `p: *const [u8]` or `*const dyn Display`, `ptr::eq` of two `Arc<[u8]>`.
- **Root cause**: the operator was made a call of the pointer's `PartialEq`, which core writes with the
  operator.  Only a pointer of one word was compared here.
- **Why nothing caught it**: the suite compared thin pointers.
- **Fix and test**: `FunctionLowering::compare_wide`.  `rust/run/wide-pointers.rs`, which fails without
  the fix.
- **Class**: a new one: an operator the language has is left to an impl that is written with it.
- **Structure**: a call that lowering makes for an operator of a type that has it in the language is an
  internal error.

### 2026-12-25 Rust: `Deref::deref` of an unsized struct gets no length
- **Symptom**: a wrong length, then a crash.  Rust only, found by the `Debug` of Rust 1.97's `CStr`; every
  level and target, in programs without the library's files too.
- **Reduced**: `struct B([u8]);` with a `Deref` to `[u8]`, and `b.len()` or `(**b).len()` of a `b: &B`.
- **Root cause**: a place that is dereferenced by a function handed it its own address alone, as if what
  has a `Deref` of its own had a size.  The function read the two words of a reference to it at the bytes
  themselves.
- **Why nothing caught it**: the suite's types with a `Deref` were all sized; where a reference is
  coerced (`Adjustment::Dereference`), the whole reference was passed.
- **Fix and test**: `FunctionLowering::reach_place` passes the length or table too.
  `rust/run/dereferenced-unsized.rs`, which fails without the fix.
- **Class**: a new one: an address stands for a wide reference.
- **Structure**: a value that is a pair is a type of its own in the front end's lowering, so that an
  address cannot be passed where one is wanted.

### 2026-12-25 Rust: a value in a packed type is dropped where it is not aligned
- **Symptom**: a destructor runs with a `self` that is not aligned.  Rust only, found by a review; every
  level and target.  With a field of 16 bytes' alignment it can fault.
- **Reduced**: `#[repr(C, packed)] struct P { a: u8, x: L }`, `v[0].x = L(2);`, where `L(u64)` has a
  destructor that prints its address; also the rest of `p.i` after `p.i.x` is moved out.
- **Root cause**: the copy to an aligned slot was made for a field directly in a packed type.  An
  assignment did not ask at all, and a field of a field, or an element, asked only the nearest type.
- **Why nothing caught it**: the test (`rust/run/packed.rs`) let whole values go out of scope, and x86-64
  allows the access.
- **Fix and test**: `FunctionLowering::packed_around` looks at the whole place, and every drop in a
  packed place goes through `aligned`.  `rust/run/packed-drop.rs`, which fails without the fix.
- **Class**: a new one: an address that claims more alignment than it has.
- **Structure**: an address carries the alignment it is known to have, so that passing it on as a
  reference to a type that needs more is an internal error.

### 2026-12-25 Rust: `extern "C"` has a `__m128i` in integer registers
- **Symptom**: C and Rust functions that pass each other vectors read the wrong registers.  Rust only,
  found by a review; x86-64, every level.
- **Reduced**: `extern "C" { fn c_add(a: __m128i, n: i32, b: __m128i) -> __m128i; }`, defined in C.
- **Root cause**: the front end's `__m128i` is a struct of two `i64`, and was classified as one.
- **Why nothing caught it**: Rust called only Rust, where both sides had the same mistake.
- **Fix and test**: the type is marked as a vector (`Representation::is_vector`) and
  `PassingRules::vector` says where it goes; a `__m256i` is refused.  `rust/run/core-arch-abi.rs`, linked
  with a C file, which fails without the fix.
- **Class**: a new one: two languages disagree about a call.
- **Structure**: `vtest` for calls between Rust and C over the argument types of `src/test/abi`.

### 2026-12-25 Rust: `Vec::retain` drops after it has asked for every element
- **Symptom**: destructors run later, and in another order, than with rustc.  Rust only, found by a
  review; every level and target, with `--sysroot`.
- **Reduced**: `v.retain(|d| { println!("ask {}", d.0); d.0 % 2 == 0 })`, whose elements print as they drop.
- **Root cause**: the library read is Rust 1.49's, which swaps what goes to the end and truncates; since
  1.52 each one is dropped as it is found.
- **Why nothing caught it**: the test of `retain_mut` had elements without a destructor.
- **Fix and test**: `prelude.cpp` has both methods, in place of the library's.
  `rust/run/retain-order.rs`, which fails without the fix.
- **Class**: none of the code generator's: an old library.
- **Structure**: the library of a newer Rust (`PLAN-rust.md`, R8 step 2).

### 2026-12-25 Rust: in the 2015 edition a name is looked up in the wrong order
- **Symptom**: none in a project; Rust only, found by a review and by the test made for it.  Every
  level and target.
- **Reduced**: with `--edition=2015`, `use late::g;` in a module that has a `late` of its own took that
  one, not the crate's root's; `drop(x)` in a module called the root's `fn drop`, not the prelude's; and
  with `--extern a=a.rs`, `use a::f;` and `::a::f()` called the crate's `f` though the root has a `mod a`.
- **Root cause**: until 2018 a `use` path begins at the crate's root, and other paths where they are
  written.  Both went through one function, `Unit::look_up`, which tried the module, the crates, the
  root and the prelude in turn, so each kind saw names that only the other has.
- **Why nothing caught it**: the test of 2015 paths (`rust/run/crates/text.rs`) has each name in one place
  only, where the order does not matter.
- **Fix and test**: the parser marks a 2015 `use` as a path from the root (`Path::is_global`), and
  `look_up` no longer asks the root.  `rust/run/names-of-2015.rs`, which fails without the fix.
- **Class**: a new one: a name bound to the wrong item, before there is a type.
- **Structure**: one entry for each rule of the reference's names chapter, with a test that has the name
  in every place that the rule orders.

### 2026-12-25 A loop that adds an int from memory to 16-bit elements adds its two halves in turn
- **Symptom**: every second element is wrong, `-O2` and `-O3`, seen on x86-64; the pass is arm64's too.  Found
  by random VIR functions run in the interpreter before and after each pass.
- **Reduced**: with `*p` 0x12345 this adds 0x2345 and 1 in turn:
  ```
  void f(unsigned short *restrict a, const int *restrict p) { for (long i = 0; i < 16; i++) a[i] += *p; }
  ```
- **Root cause**: `vsplat` to `i16x8` takes the low half of an `i32`, as there is no 16-bit scalar.
  `vector-scalars` loads a number into a vector register when only vectors of lanes of its size read
  it, and asked for the size of `type_element`, which is that `i32`'s: it splat all 32 bits.
- **Why nothing caught it**: the loops of the vectorizer's tests add constants or parameters, or keep a
  loop for the rest that reads the number too, which stops the pass.  `vir-equiv` and `vir-slots` had
  no such function.
- **Fix and test**: `type_lane_size`.  `vcc/loop-vector-narrow-splat.c` fails without the fix at `-O2` and `-O3`, and
  `vir/pass/vector-scalars/keep-never-splat-half.vir` does.
- **Class**: A.
- **Structure**: random programs of every type through every pass; `type_element` answers two questions (the type
  of an operand, the size of a lane) that differ for this one type.

### 2026-12-25 Too few rounds of a loop that steps its counter as a byte on one way and an int on another
- **Symptom**: a loop ends too early, `-O1` and up, x86-64 and arm64.  Found by review.
- **Reduced**: with `s` all 0 but `s[2] = 'a'` this is 259 rounds, and was 3:
  ```
  int i = 254, n = 0;
  while (i != 257) {
      n++;
      if (s[n & 1023] == 'a') { i = (unsigned char)(i + 1); continue; }
      if (s[n & 1023] == 'b') return -n;
      i = i + 1;
  }
  ```
- **Root cause**: `loop_trips` of `unroll-branches` counts rounds by one step, which every latch
  has to take.  It did compare the widths of the latches, and set `counts` to false; the next
  statement assigned `counts` anew, from the last latch alone.
- **Why nothing caught it**: the comparison had no test, so nothing showed that it did nothing.
  The pass's fixtures have one latch, or latches that step alike.
- **Fix and test**: the assignment keeps what the comparison found.
  `vcc/loop-latches-byte-and-int.c` fails without the fix at `-O1`, `-O2` and `-O3`, and
  `vir/pass/unroll-branches/keep-never-narrow-latch-first.vir` does; `...-last.vir` has the other
  order, which was right.
- **Class**: new: a check whose answer is overwritten.
- **Structure**: a check that refuses returns, so that no later statement can take it back; and each
  reason to refuse has a `keep-never` fixture that was seen to change without it.

### 2026-12-25 The upper half of a splat of 8 bytes is zero behind an insert of 4
- **Symptom**: x86-64, `-O1` and up, SSE2, v3 and v4: lanes 2 and 3 of a vector are 0.  Found by
  the review of a pull request that fixed the mirror case.
- **Reduced**: with `F` four floats and `D` two doubles,
  ```
  F f(const double *p, float x) { F v = (F)(D){*p, *p}; v[1] = x; return v; }
  ```
- **Root cause**: the lowering of `vsplat` leaves out the `shufpd` that copies the low 8 bytes up
  when the next instruction is a `vinsert` into lane 1, which writes the upper half.  It asked for
  the splat's lane width, 8, and took the insert's to be the same.  That held while a `bitcast`
  stood between vectors of two types; since the lowering reads through those (`copied_value`,
  `folds.cpp`) the insert can be of a float, whose lane 1 is in the lower half.
- **Why nothing caught it**: the rule's test (`asm-shape/x64-vector-zero-and-low.c`) has 8-byte
  lanes only, and no run test wrote a narrow lane of a vector made from wide ones.  The VIR is right,
  so the verifier and `vtest vir-equiv` have nothing to say.
- **Fix and test**: the insert's lanes have to be 8 bytes wide.  The other places of
  `arch/x64/vir/instructions.cpp` and `folds.cpp` that leave out an instruction for the one behind it
  were read for the same: they compare the widths or the types.  `vcc/splat-then-narrow-insert.c`
  (and `-avx2`), which fails without the fix at `-O1`, `-O2` and `-O3`.
- **Class**: A (which bytes the reader reads was taken from its lane number alone).
- **Structure**: one question, "which bytes of v does instruction q read", answered from q's own
  type, for every rule that leaves bytes unmade; `splats_low` (`operators.cpp`) already asks so.

### 2026-12-25 Rust: what the ends of a `for` loop's range leave behind is dropped in the loop
- **Symptom**: a double free, or a lock that is released after the first iteration, at every
  level; with no iteration, a destructor that does not run.  Found by review.
- **Reduced**:
  ```
  let s = String::from("abc");
  for i in 0..s.to_uppercase().len() { println!("{i}"); }     // free(): double free
  for _ in 0..made(0).0 {}                                    // made(0).1 is not dropped
  ```
- **Root cause**: `lower_for_range` opened the loop before it evaluated the two ends, so their
  temporaries were above the mark from which the end of the body drops what the body made.
- **Why nothing caught it**: the loops over iterators and arrays evaluate their head first, and
  had the tests; the ends in the tests of ranges had no destructors.
- **Fix and test**: the ends are evaluated, then the loop is opened.
  `rust/run/for-range-temporaries.rs`, `rust/run/core-promotion-cells.rs` (its last part).
- **Class**: a scope that begins too early.
- **Structure**: `open_loop` takes its mark when it is called; what is evaluated once comes first.

### 2026-12-25 sema called `f(A &&)` for a C where `f(const B &)` is better
- **Symptom**: found in review: another overload is called, silently; also `f(int &&)` for an enumeration whose underlying type is
  `short` where `f(const short &)` is better.
- **Reduced**: `struct A {}; struct B : A {}; struct C : B {}; int f(A &&); int f(const B &); int r = f(C());`
- **Root cause**: `compare_standard` asked whether a reference binds an rvalue ([over.ics.rank]/3.2.3) before the rules of
  paragraph 4, which /3.2.2 puts first.
- **Why nothing caught it**: the ranking tests had one rule decide each call, never two that disagree.
- **Fix and test**: paragraph 4's rules follow the ranks.  `cxx/run/sema-ranking-derived-before-references.cpp`: a program without
  the fix returns 1.
- **Structure**: none: the order is the standard's text, now also the order of the code.

### 2026-12-25 sema took a member template's partial specialization for a value of another type
- **Symptom**: found in review: `M<long>::I<i2>` was the specialization for `auto (*P)(T, U)`, with `int i2(int, long)`.
- **Reduced**: `template<class T> struct M { template<auto> struct I { static const int v = 0; }; template<class U, auto (*P)(T, U)>
  struct I<P> { static const int v = 1; }; }; int i2(int, long); int r = M<long>::I<i2>::v;` was 1, clang's is 0.
- **Root cause**: a value's type was matched against the parameter's declared type with the enclosing `T` still open.
- **Why nothing caught it**: the tests had the partial specializations of namespace-scope templates, or values that fit.
- **Fix and test**: the declared type with every argument in it must be the value's.
  `cxx/run/sema-partial-specialization-enclosing-type.cpp`: a program without the fix returns 2.
- **Structure**: none.

### 2026-12-25 One specialization for every `this + x` of a template (sema)
- **Symptom**: HarfBuzz does not assemble ("invalid symbol redefinition"): `operator+<gvar_GVAR<T, T0> const *>`, a template's own
  parameters in the symbol, once per use; internal error where the operator's body uses the type.
- **Reduced**: `template <int N> struct O { template <class B> friend int operator+(const B &, const O &) { return N; } };` and
  `this + o` in a member of `template <class A> struct G { O<1> o; ... };`.
- **Root cause**: an operator waited for the instantiation when an operand is an object of the class being defined, not when it is
  a pointer to one, as `this` is; the overload was chosen for `G<A> *` itself.
- **Why nothing caught it**: the tests' operators of the current instantiation take objects.
- **Fix and test**: `ExpressionRules::dependent_operation` asks for any type naming the current instantiation where an operand's class
  may overload.  `cxx/run/temp.dep-operator-of-this-pointer.cpp`.
- **Class**: a pattern's expression used for the instance's own.

### 2026-12-25 `vm<int>>1` shifted (both C++ analyses)
- **Symptom**: found in review: `vm<int>>1`, `vm` a variable template, was `vm<int> >> 1`; at every level and target, also in constant
  expressions.
- **Reduced**: `template<class T> int vm = 701; int f() { return vm<int>>1; }` returned 350; clang's 1 is `vm<int> > 1`.
- **Root cause**: the parser ends the template-argument-list with the first `>` and makes a relational-expression of the second
  ([temp.names]/3), but the tree's child is the whole token `>>`, which the analyses read the operator from.
- **Why nothing caught it**: the tests of the split ended two lists with it; the tree's dump writes the second half as `>`.
- **Fix and test**: `syntax_operator` tells the operator from the node's kind, for the mangler too (`rs` was in the names of
  functions constrained by such an expression).
  `cxx/run/template-argument-list-closed-by-shift-token.cpp`: a program without the fix returns the wrong value.
- **Structure**: a tree child that stands for a part of a token and says so.  (`>=` and `>>=` no longer end a list: they are whole
  tokens, and `vm<L<int>>=8` had become a shift.)

### 2026-12-25 Rust: a reference to a value made from parts of constants
- **Symptom**: a reference that a function returns is to its own frame, at every level.  The
  first needs no destructor at all.  Found by review.
- **Reduced**: with `struct D(i32)`, which has a destructor,
  ```
  const Q: P = P { a: 1, b: 2 };
  fn a() -> &'static P { &P { a: 7, ..Q } }
  const K: (Option<D>, u32) = (None, 5);
  fn b() -> &'static (Option<D>, u32) { &(K.0, 7) }
  const Z: (([D; 0],), u32) = { let a = (([],), 5); a };
  fn c() -> &'static (([D; 0],), u32) { &Z }
  ```
- **Root cause**: a struct expression with a base was never promoted; a field or an element was
  taken to have whatever its type may have; and so was a part that has no bytes.
- **Why nothing caught it**: the tests of the entries below took whole constants.
- **Fix and test**: `CrateLowering::known_data` finds a part among the bytes of its constant, a
  base is asked as any other operand, and `data_has` goes into parts without bytes.
  `rust/run/promotion-parts.rs`.  What is left is in `doc/PLAN-rust.md`, "Known gaps".
- **Class**: the one of the two entries below.
- **Structure**: "not promoted" is a silent answer; the check in the plan would make it an error.

### 2026-12-25 Rust: a reference to a constant whose value is computed, or could have a cell
- **Symptom**: a reference that a function returns is to its own frame, at every level.  And
  `&&K` of a constant with a `Cell` was one cell in memory that cannot be written: `set` crashed.
  The first was found by review, the second while it was fixed.
- **Reduced**: with `struct D(u32)`, which has a destructor,
  ```
  const A: (Option<D>, u32) = { let x = (None, 5); x };
  fn a() -> &'static (Option<D>, u32) { &A }                  // also &Self::Z, &O::Z.n
  fn b() -> &'static (Option<Cell<u32>>, u32) { &(None, 4) }
  ```
- **Root cause**: whether a constant has something to drop was read off the expression of its
  value, and an associated one had none to read; whether it has a cell was still asked of its
  type, and of what a borrowed operand borrows not at all.
- **Why nothing caught it**: the tests of the entry below had literals only, and no cells.
- **Fix and test**: `CrateLowering::data_has` asks the bytes the constant was evaluated to, for
  both, and `is_shareable` is the one question before a value becomes shared data.
  `rust/run/promotion-constants.rs`, `rust/run/core-promotion-cells.rs`.
- **Class**: the one of the entry below, whose fix covered one of the ways there.
- **Structure**: a question about a constant's value is asked of the value.

### 2026-12-25 Rust: an `f32` literal is rounded twice
- **Symptom**: found in review: `let x: f32 = 1.00000005960464477540;` is 1, not 1.0000001, in code and in a static.
- **Reduced**: the line above.
- **Root cause**: the lexer kept a literal as an `f64`, made an `f32` where its type is known.  A value just above the middle
  of two `f32` becomes the middle in an `f64`, and is then rounded to even.
- **Why nothing caught it**: it was in the plan's known gaps as an inaccuracy; no test had a literal that shows it.
- **Fix and test**: a token has both values, each read from the digits (`Token::single`).  `rust/run/casts-to-wanted.rs`
  (its last part).
- **Class**: a value rounded before its type is known.

### 2026-12-25 Rust: a borrowed value of a constant with a destructor
- **Symptom**: a destructor does not run, at every level; and a reference that a function
  returns is to its own frame.  Found by the review of a pull request that had nothing to do
  with it.
- **Reduced**: with `struct D(u32)`, which has a destructor,
  ```
  const A: W = W { d: D(1), n: 2 };
  println!("{}", A.n + 1);                       // the copy of A is not dropped
  fn pair() -> &'static (Option<D>, u32) { &(None, 7) }     // reads 0 for 7
  ```
- **Root cause**: whether `&e` is a constant of the program was asked of the type of `e`.
  In the first program that is `u32`, whatever is dropped behind it; in the second the type
  could have a destructor and the value has none.
- **Why nothing caught it**: the tests of promotion had no destructors, being older than
  those, and the tests of destructors printed variables, not expressions of constants.
- **Fix and test**: the pull request that adds this entry; `CrateLowering::value_has` asks
  the value, and `is_promotable` asks it of every part that is borrowed or taken apart.
  `rust/run/promotion-destructors.rs`; without the fix twelve lines of it are missing and one
  is wrong.
- **Class**: the one of the closures below: a rule that was right until a later step, here
  destructors, made it false.
- **Structure**: a value that needs no memory of its own is decided in one place, for its
  parts too.

### 2026-12-25 arm64: an early return or sibling call leaves the caller's d8-d15 changed
- **Symptom**: found by reading, in a review of the repository: a function whose inline asm clobbers one of d8-d15 returned
  without restoring any of them, at `-O1` to `-O3`; a caller that kept a `double` there read another number.
- **Reduced**: `int f(int a, int b) { __asm__ volatile("movi v8.2d, #0" ::: "d8"); if (a) return one(b); return two(b); }`.
- **Root cause**: `a64_tail_expand` copies the epilogue to a return in the middle and to a sibling call.  It copied the
  loads of the general registers; the vector pairs, which the prologue saves for such an asm and for `preserve_all`,
  were loaded only in the epilogue at the function's end.  A `preserve_all` function escaped: its nine or more
  general registers made the copy too long, so its returns branch to that one.
- **Why nothing caught it**: the asm clobber tests (`vcc/vir_asm_clobbers.c`) have one return at the end and no sibling call; the
  random asm programs' callers keep nothing in d8-d15.
- **Fix and test**: the copy loads the vector pairs too, and they count in its length.
  `vcc/a64_exits_restore_d8_d15.c` calls seven functions with d8-d15 set and compares all eight registers: 34 were changed at each of
  `-O1` to `-O3` without the fix.
- **Class**: new: one thing written in several places (the epilogue is written in three: the copy, the printer, the object writer).
- **Structure**: the epilogue is one list of records that all three emit.

### 2026-12-24 Rust: a closure has more of a variable than it uses
- **Symptom**: a string printed as nothing, read after it was freed, at every level; found
  by writing a program for each known gap of the front end.
- **Reduced**:
  ```
  let s = (String::from("a"), String::from("b"));
  let f = || { let _x = s.0; };
  f();
  println!("{}", s.1);                       // empty
  fn reader(&self) -> impl Fn() -> u32 + '_ { || self.count }   // refers to the variable self
  ```
- **Root cause**: a closure captured whole variables, as before the 2021 edition, on the
  assumption that only its size could tell.  That was true while no value had a destructor
  that moved, and never of a closure that is returned: it refers to a variable of the
  function that has ended.
- **Why nothing caught it**: the plan listed it as a difference in size.  There is no borrow
  checker, which in the 2018 edition refuses both programs.  Valgrind sees the first; it was
  not run on such a program.
- **Fix and test**: the pull request that adds this entry; captures are places (`Capture::steps`); `rust/run/core-captures.rs`.
  Without the fix the first program above prints an empty line, and the second, called after
  its function has returned, crashes at `-O0`.
- **Class**: a new one: a rule of the language left out with an argument that a later step made
  false.
- **Structure**: what a front end leaves out is refused, not approximated, where the program
  would be valid.

### 2026-12-24 Rust: `self: &&Self` is given the wrong pointer
- **Symptom**: a method whose receiver is a reference to a reference, or to an `Rc`, read its
  fields from the pointer's own memory.
- **Reduced**: `impl S { fn f(self: &&Self) -> u32 { self.n } }`, called as `(&&s).f()`: a crash
  at `-O0` and `-O2`.
- **Root cause**: only `Box<Self>`, `Rc<Self>` and the like were known as receivers that are not
  `Self` or one reference to it; any other was taken for `&self`.
- **Why nothing caught it**: no test had such a receiver, and nothing refused one that was not
  understood.
- **Fix and test**: the pull request that adds this entry; `rust/run/core-receivers.rs`.
- **Class**: A (what the front end does not know of a receiver is recorded nowhere).
- **Structure**: a receiver's type is compared with what the call passes, as every argument is.

### 2026-12-24 A switch on a spilled value goes to the wrong case
- **Symptom**: x86-64, `-O1` to `-O3`: with the selector in a spill slot the first compare reads the
  slot itself (`cmpq $0, 128(%rsp)`) and the next ones a register that was never loaded
  (`cmpq $1, %r12`); in the table form the jump is indexed by it.  Never on main: found by the
  review of the pull request that made it, in 6 of 130 generated programs.
- **Reduced**: sixteen values live over a loop with a `switch` on one of them (the test).
- **Root cause**: 592d636a38 marks a reload that only its own instruction reads as dying there, and
  the fold took that for "no record reads it behind the next branch".  A switch is one VIR
  instruction and many records, with branches between them.  The older mark, on loads, had an
  exception for it that the new one did not take over.
- **Why nothing caught it**: the allocation checker sees VIR instructions, and the fold comes after
  it.  No test switched on a spilled value.
- **Fix and test**: a switch's selector never gets the mark, nor a reload that a cast hands on in
  its own register; `cxx/run/switch-on-spilled-value.cpp` (without the fix: wrong at `-O1` to `-O3`),
  `vir-alloc/reload-read-by-switch.vir`.
- **Class**: B (one fact about liveness, derived in two places).
- **Structure**: the lowering of an instruction knows which record reads an operand last, and
  should be what says so.

### 2026-12-24 An exception thrown behind an early epilogue crashes
- **Symptom**: x86-64, `-O1` to `-O3`: a function with a tail call or a return in its middle, and
  behind it a call with arguments on the stack that throws: the unwinder crashes.  On main.
- **Reduced**: `u f(u (*p)(u, u), u a, u b, u c) { u k = id(c); if (b == 1) return p(a, k); return
  eight(a, b, c, k, k + 1, k + 2, k + 3, k + 4) ^ k; }`, where `eight` throws.
- **Root cause**: the stack arguments' `subq` was followed by `.cfi_adjust_cfa_offset 16`, which
  counts from the last offset the assembler wrote.  That was the epilogue's 8: vas, as clang's
  assembler, does not bring the offset back at `.cfi_restore_state`.
- **Why nothing caught it**: the exception tests throw from calls with register arguments, or from
  functions with one epilogue, at the end.
- **Fix and test**: the printer writes the offset itself (`.cfi_def_cfa_offset`);
  `cxx/run/except.throw-behind-early-epilogue.cpp` (without the fix: aborts at `-O1` to `-O3`).
- **Class**: B (the printer and the assembler each keep the offset).
- **Structure**: rows made from the frame's state, none relative to the row before.

### 2026-12-24 A tail call reads its target from the frame it has left
- **Symptom**: x86-64, `-O1` to `-O3`: `addq $664, %rsp; jmpq *(%rcx,%rax,1)` with `%rcx` in the old
  frame.  Wrong when a signal handler runs between the two.  Never on main: found by review.
- **Reduced**: `S z[2] = {q[0], q[1]}; return z[i & 1].f(a, b);`
- **Root cause**: the fold of e775868524 asked whether the epilogue leaves the address registers
  alone, not whether what they point to is still there.
- **Why nothing caught it**: it takes a signal at one instruction.
- **Fix and test**: a load that may be from the frame is not marked for a tail call to read;
  `asm-shape/x64-tail-call-target-in-frame.cpp` (without the fix: `jmpq *(` in `from_frame`).
- **Class**: A (that the frame ends is recorded nowhere).
- **Structure**: the epilogue as a record that writes the frame, so that no load moves over it.

### 2026-12-24 Behind a merged branch a value is that of one side
- **Symptom**: both targets, `-O1` to `-O3`: a jump passes on the wrong side's value, or one that
  does not dominate it, which the verifier or the allocation checker then refuses.  Never on
  main: found by `asm-random` in CI.
- **Reduced**: `test/vir/pass/thread-branches/change-read-by-jump-after-merge.vir`.
- **Root cause**: how long a jump's argument list is, its target's parameters say.  thread-branches
  gave a block new parameters before it renamed the jumps there, so the rename went on into
  whatever list came next in the pool.
- **Why nothing caught it**: the pass's fixtures had one value to merge, or no list right behind.
- **Fix and test**: the jumps get their new lists before anything is renamed; the fixture above
  (without the fix: the loop multiplies by one side's value).  Ordinary code met it too:
  `cxx/run/branch-decided-value-passed-on.cpp` lost an assignment at `-O2` without the fix.
- **Class**: a new one: a length kept somewhere else than the list.
- **Structure**: the list has its length, and the verifier compares it with the target's.

### 2026-12-24 `-fwrapv` is ignored by sema's lowering
- **Symptom**: with `-fsema2 -fwrapv` (or `-fno-strict-overflow`), `-O1` and up, a signed sum that
  wraps is taken for one that cannot: `p[i + 1]` with `i` the greatest int reads four bytes past
  2^31 elements up instead of as many down, and crashes.  On main; not in a project.
- **Reduced**: `int indexed(const int *p, int i) { return p[i + 1]; }`
- **Root cause**: `nsw` on an instruction is a promise that the front end makes.  The old
  lowering asks the option each time it makes it, sema's read the type alone ([expr.pre]/4) in
  two places, and the builder that both go through wrote down what it was told.
- **Why nothing caught it**: the one test of the option (`cxx/run/vir-direct-wrapv`) runs under
  sema too, but compares `x + 1 > x`, which nothing folded.  It failed when the simplifier learnt
  `x + 1 > y`.
- **Fix and test**: the builder knows the option (`FunctionBuilder`, `signed_wraps`) and drops the
  promise; `cxx/run/signed-sum-wraps.cpp` (without the fix: a crash at `-O1` and `-O2`).
- **Class**: B (two lowerings, and an option that only one of them read).
- **Structure**: what an option takes away is taken away in the builder, not where each front end
  asks for an operation.

### 2026-12-24 A function returns instead of throwing behind a loop
- **Symptom**: a loop followed by a block that does not return (`throw`, `abort()`): when the
  loop ends the function returns, with whatever is in the result register.  x86-64, `-O1` to
  `-O3`, on main since edff3c6208 of the same day.  Found when `rotate-loops` was made to turn
  more loops round: `cxx/run/except.ctor-unwinding-order` lost two lines of its output.
- **Reduced**: with a frame made at the entry, an earlier return and the loop's test last:
  ```
  int counted(int k, int n)
  { note(0); if (k) return k; int s = 0;
    for (int i = 0; i < n; i++) { note(i); s += i; }  throw s; }
  ```
- **Root cause**: cold blocks go behind the others, and the epilogue in front of the first of
  them, so that the last block that returns falls into it.  A branch is lowered from the block
  order: its other way needs no jump when that block is next.  The epilogue is in no order, so
  the loop's `jne` fell into it instead of into the cold block.
- **Why nothing caught it**: VIR was right after every pass, and its verifier, `-fvir-check` and
  the interpreter stop there.  The suites had loops in front of a throw only where
  shrink-wrapping puts the return elsewhere, or with a block of the loop's exit between.
- **Fix and test**: `vx_target_before_cold` jumps to the cold block when what is in front of the
  epilogue can fall through; `cxx/run/loop-before-cold-block.cpp` (without the fix: exit status 3
  at `-O1`, `-O2` and `-O3`).
- **Class**: A (that a block falls through is recorded nowhere, and what was put between did not ask).
- **Structure**: the epilogue as a block of the layout, so that whoever asks for the next block
  gets it.

### 2026-12-24 A store in front of an asm goto is lost when the fall-through stores again
- **Symptom**: arm64, `-O1` and up, both analyses: a local kept in its stack slot has its old
  value behind the label of an `asm goto`.  Found by random programs, not by a project; the
  kernel uses `asm goto` widely.
- **Reduced**: `x = a * b; asm goto("b %l0" :::: out); x = a + b; out: use(x);` with `x` in
  memory for a handler: the first store was gone.
- **Root cause**: the clean-up of arm64's records (`slots` in `arch/a64/codegen/opt.cpp`)
  drops a frame store that a later one in the same block overwrites.  Its blocks end at
  branch records and start at labels that are jumped to.  The asm is a record of text, no
  branch, and nothing marked the place behind it, so both stores were in one block.  An
  invoke had such a label already.
- **Why nothing caught it**: VIR was right, and so was the allocation: `-fvir-verify` and
  `-fvir-check` end before the records are cleaned up, and cannot see it.  The `asm goto`
  tests store nothing to a slot on both sides of the asm.
- **Fix and test**: the lowering puts an external label behind an `asm goto`
  (`a64_vir_asm_lower`).  `cxx/run/asm-goto-store-in-front.cpp` (exit 1 on arm64 at `-O1` to
  `-O3` without it) and `asm-shape/arm64-asm-goto-store.cpp`.  x86-64 cannot have the bug: no
  pass over its records removes a store, and an inline asm there is a barrier with unknown
  successors.
- **Class**: C (a check that shares the checked code's view) for the missing alarm.
- **Structure**: a record that can leave the block says so itself; a check of the records
  after the clean-up against the ones before it.

### 2026-12-24 Saved registers go into the caller's frame beside an exception handler
- **Symptom**: a function with an exception table whose calls were all inlined, and that
  writes callee-saved registers, crashes on its return: x86-64, `-O1` to `-O3` and `-Os`, both
  C++ front ends.  `-O0` and `-fno-omit-frame-pointer` are right.  Never on main: found by the
  review of the pull request that made it, where 24 of 25 generated programs crashed.
- **Reduced**: `handler` in the test below.
- **Root cause**: `x64_two_address_convert` settles whether the body does without a frame, and
  asks for that whether any slot was given out.  dc42d85e90 moved the slots of the saved
  registers behind it, to save only registers that the final records write.  The function was
  called frame-free and then got saves: no `push %rbp`, saves below the caller's `%rbp`, and
  `%rsp` not raised before `ret`.  Most functions address their frame from `%rsp` and were
  not hit; one with an exception table keeps `%rbp`.
- **Why nothing caught it**: the suites have many handlers, but around calls that stay, and a
  call rules the frame-free form out.  The allocation checker sees VIR, not the prologue.
- **Fix and test**: giving out a save slot clears `frame_free`;
  `cxx/run/saved-registers-beside-handlers.cpp` (without the fix: a crash at `-O1` to `-O3`
  and `-Os`) and `asm-shape/x64-saves-beside-handlers.cpp` (without it: no `pushq %rbp`).
- **Class**: A (that the frame's shape is settled is recorded nowhere, so it could be changed
  afterwards).
- **Structure**: the row "The shape of the frame is decided once" of the table.

### 2026-12-24 C ignores the FP_CONTRACT and FENV_ACCESS pragmas
- **Symptom**: none in a project; found by the review of 2026-12-24.  C, every level: with
  `#pragma STDC FP_CONTRACT OFF`, `a * b + c` is still one fused operation (arm64); with
  `#pragma STDC FENV_ACCESS ON`, `1.0 / 3.0` is folded in the default rounding mode, and an
  unused division raises no exception.
- **Reduced**: `double f(double a, double b, double c) { _Pragma("STDC FP_CONTRACT OFF") return a * b + c; }`
  with `f(1 + 0x1p-30, 1 - 0x1p-30, -1)`: `-0x1p-60` for 0.
- **Root cause**: the C front end skipped every `STDC` pragma.  The back end had both properties
  (a function's flags, for C++ and for `-ffp-contract=`), and nothing told it.
- **Why nothing caught it**: the pragma's tests were C++ ones, and a skipped pragma has no
  diagnostic.
- **Fix and test**: the commit that adds this entry; `src/test/vcc/pragma-stdc.c` and
  `src/test/asm-shape/a64-fp-contract-pragma.c` fail without it.
- **Class**: new: a construct that is accepted and dropped.
- **Structure**: a pragma that changes what a program means is to be handled or reported, not skipped.
  C++ still skips FENV_ACCESS, in both analyses.  The flags are a function's: OFF in
  one block counts for all of it, ON only when it holds at every statement.

### 2026-12-24 The tags of an inline namespace are missing from symbols
- **Symptom**: none in a project; found by the review of 2026-12-24.  The default C++ analysis:
  a function that returns `std::string`, or a variable of its type, has a symbol without
  libstdc++'s `B5cxx11`, so it does not link with what another compiler built; and a static variable
  of a template or inline function is another one than the other compiler's.
- **Reduced**: `#include <string>` and `std::string f() { return {}; }`: `_Z1fv` for `_Z1fB5cxx11v`.
- **Root cause**: a namespace's `abi_tag` was dropped, on the belief that clang never writes it.
  It is not written after the namespace's name, but it is a tag of the classes in it, which a
  name outside must have.
- **Why nothing caught it**: the test of `abi_tag` had the belief as its expectation, for
  functions of the namespace itself; the projects are built with libc++, which has no such tag.
  The first fix then guessed which tags a name has already from the types of the function, where
  the symbol of a specialization writes its template's (`Da`, `T_`): found by review before it
  reached main.
- **Fix and test**: the commit that adds this entry, and the one that finds the tags by writing the
  name and taking it back, as clang does; `src/test/cxx/mangle/abi-tag.cpp` and
  `cxx/run/abi-tag-written-names.cpp`, whose symbols are clang's.
- **Class**: new: a rule of the ABI believed, not checked.
- **Structure**: none known; an expectation of a symbol is to be another compiler's answer.

### 2026-12-24 `__is_target_arch` and its like answer 0
- **Symptom**: none in a project; found by the review of 2026-12-24.  C and C++, every target:
  `#if __is_target_arch(x86_64)` is false, so the program takes the branch of another target.
- **Reduced**: `int x = __is_target_os(linux);` is 0.
- **Root cause**: the answers were taken from clang once, for a list of operands which had none
  that is true, and an operand that is not in the table is 0.
- **Why nothing caught it**: no test asked, and a query of an unknown operand is valid.
- **Fix and test**: the commit that adds this entry; `driver-target-queries-*` in
  `src/tests.cmake`, nine triples.
- **Class**: new: a table's missing row is an answer.
- **Structure**: what depends on the target is computed from the target, not looked up.

### 2026-12-24 What a class, a template or a function's type says about linkage is misread
- **Symptom**: none in a project; found by the reviews of 2026-12-24.  The default C++ analysis:
  an inline static data member template is initialized once in each unit that uses it; a `static`
  variable template at namespace scope, a closure in its initializer, or a static partial
  specialization is one object for all units; a variable template or a static variable of a function
  template whose type or argument is local to an inline function is initialized once in each; a function or variable whose type
  is a closure or local class of an inline function is not found by other units; a static member
  function of a local class in a conversion function or friend is called at address 0.
- **Reduced**: `struct S { template <class T> static inline int m = f(); };`;
  `template <class T> static int n = f();`; `inline auto mk() { return [] {}; }  void take(decltype(mk()) f) {}`;
  `struct J { operator int() { struct L { static void s() {} }; L::s(); return 0; } };`.
- **Root cause**: four answers to "whose is it" taken from the wrong place.  `static` was read as
  internal linkage in a class too, and at namespace scope was recorded for the specialization and not
  for its template, which the emitter asks.  "No linkage" was taken for "no other unit has the
  type", which is false when the function around the type is inline; the emitter corrected that
  for a symbol, and not for its guard.  And the body of a conversion
  function or friend was analysed with the class still marked as being defined, so a class in the
  body became its member.
  The first two fixes covered the forms that were reported; reviews with programs of two units found
  the same mistakes one step away each time: a static partial specialization's closure, and a friend
  defined in a class template, specialized for a type of the unit.
- **Why nothing caught it**: the programs are one unit, where a missing guard and a shared or local
  symbol show nothing; the symbols recorded beside each program are compared with clang's only when
  they are written, and no program had these forms.
- **Fix and test**: the commit that adds this entry; in `src/test/cxx/run`,
  `class.local-in-class-functions.cpp` and `basic.link-visible-local-type.cpp` do not compile without
  it, and `temp.static-member-template-guard.cpp` has other symbols; `src/test/cxx/abi/shared_entities`,
  two units, prints other lines or does not link.  Afterwards: members and type information of a unit's
  own types, `extern template`'s inline static members (`abi/extern_template`), and under `-fsema2` a
  closure in a variable template's or static member's initializer, which was numbered in the function
  that used it (`temp.closure-in-variable-template.cpp`: two closures got one name).
- **Class**: new: the linkage of a name.
- **Structure**: one function that answers linkage as clang does (internal, unique to the unit, visible
  without linkage, external), asked by the declaration, the emitter and the mangler.  A specialization's is
  now decided at its declaration and the emitter's guards follow its symbols; the mangler still derives
  its own.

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

### 2026-12-24 A gather's mask not evaluated (found in review)
- **Symptom**: in C, `_mm512_mask_i32gather_epi32(src, (calls++, 0xffff), at, p, 4)` left
  `calls` at 0, at every level.
- **Reduced**: that call; the source, the index and the base were evaluated.
- **Root cause**: a gather whose mask is known to be all ones becomes the plain gather, and
  `X86Operator::drops` names the arguments that are then evaluated only for what they do.
  For a gather it named the source, argument 0, and not the mask, argument 3: the other
  operators' dropped arguments all follow their operands, a gather's surround them.
- **Why nothing caught it**: the tests of gathers pass constants.  C++ was right by another
  way: it takes only a mask that is a constant expression.
- **Fix and test**: `drops` names both; `vcc/gather-mask-evaluated` counts each argument of
  the ymm and zmm forms (without the fix: one 0 among nine 1s).
- **Class**: B (which arguments an operator reads is said twice: by the lowering that reads
  them and by `drops`).
- **Structure**: one table of each builtin's arguments (operand, dropped, constant), from which
  both are made.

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

### 2026-12-24 Floating point used again past a change of the environment (review of #1589)
- **Symptom**: with `-ffp-model=strict`, `-ffp-exception-behavior=strict`, `-ftrapping-math`,
  `clang fp exceptions(strict)` (C) or `float_control(except, on)`, `x / y` before and after
  a call that sets the rounding mode had one value.  Found in review, before it was on main.
- **Reduced**: `double a = x / y; set(UP); double b = x / y; return b - a;` gave 0.
- **Root cause**: value numbering began to use floating-point values past calls, guarded by
  the function's `fenv` flag, which only `-frounding-math` and `FENV_ACCESS` set.  The other
  ways to ask were accepted and had no effect on it.
  The first fix missed `clang fp contract(off) exceptions(strict)` in C++, which looked at the
  pragma's first clause alone (`cxx/run/fp-exceptions-later-clause`).
- **Why nothing caught it**: the pass came with a test of `-frounding-math` alone.
- **Fix and test**: one flag for every spelling (`Options::fp_environment`,
  `pragma_reads_environment`).  `vcc/fp-exceptions-strict`, `vcc/float-control-except` and
  `cxx/run/float-control-except` print 0 for 1 at `-O1` and `-O2` with the compiler from before
  the fix; `vir-shape/simplify-fp-*` find one division for two.
- **Class**: A (what the user asked for is recorded nowhere).
- **Structure**: an option that is accepted without effect is listed as such, to be read
  before a pass relies on its absence.

### 2026-12-24 Two aligned stores become one that is not (-mstrict-align)
- **Symptom**: none in a project; found by a review of the pass, before it reached main.
- **Reduced**: `void f(double *p, V v) { p[0] = v[0]; p[1] = v[1]; }` for arm64 with
  `-mstrict-align`: one `str q0` at an address aligned by 8, a fault where the option is needed.
- **Root cause**: `pair-stores` never read `PassContext::aligned_accesses`; `merge-stores` did.
- **Why nothing caught it**: nothing tested the option, and no host here faults.
- **Fix and test**: the commit that adds this entry; `asm-shape/a64-strict-align-lanes.cpp`.
- **Class**: A (a rule about every access, asked by the passes that remember it).
- **Structure**: the verifier refuses an access wider than its claimed alignment in a function
  marked so.  The lowering ignores the option too, on every level (#1999).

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

### 2026-12-24 The static of an explicitly instantiated function is one per object file
- **Symptom**: none in a project; found by review.  The default C++ analysis: two translation units with
  `template int &number<short>();` have one function, but each its own variable, and one guard for both.
- **Reduced**: `template <class T> int &number() { static int n; return n; } template int &number<short>();`:
  `number<short>()::n` is a local symbol.
- **Root cause**: the variable was made weak when its function is `linkonce`; an explicitly instantiated
  one is weak without that, as it is emitted used or not.
- **Why nothing caught it**: the programs of `cxx/run` are one translation unit each.
- **Fix and test**: the commit that adds this entry; `cxx/run/temp.explicit-static-local.cpp`.
- **Class**: as the hidden static's guard: two symbols that belong together get their properties apart.
- **Structure**: as there.

### 2026-12-24 C drops x86-64's segment address spaces
- **Symptom**: none in a project; found by review.  C, x86-64: `*(long __seg_fs *)0x28` reads address 0x28.
- **Root cause**: an attribute that clang knows and vcc does not is skipped without a message, and
  `address_space` was one.
- **Why nothing caught it**: the only user known is the x86-64 kernel, which is not built.
- **Fix and test**: refused for now (#1799); `diag/address_space_x86.c`.
- **Class**: a construct that is accepted and dropped.
- **Structure**: an attribute that changes what a program means is to be handled or reported.

### 2026-12-24 A hidden static's guard is shared between shared objects
- **Symptom**: C++, both analyses: a static with hidden visibility is a variable of its own in each
  shared object, but its guard variable was exported.  The second object finds the first one's
  guard set and reads its own variable as 0.
- **Reduced**: `inline int &counter() { static int n = make(); return n; }` under
  `#pragma GCC visibility push(hidden)`, in a header of two shared objects.
- **Root cause**: the guard is made from the variable's name and linkage; its visibility was not
  passed on.  With the `visibility` attribute it was wrong before the pragma worked.
- **Why nothing caught it**: the symbols of guards were compared with clang's only where all is of
  default visibility.
- **Fix and test**: the commit that adds this entry; `cxx/run/guard-visibility.cpp` (its symbols
  are clang's) fails without the fix.
- **Class**: a new one: two symbols that belong together get their properties apart.
- **Structure**: a guard takes linkage, group and visibility from the variable's symbol as one
  value.

### 2026-12-24 The x86-64 assembler takes `%fs` for `%rsp`
- **Symptom**: `push %fs` is encoded as `push %rsp`, and so are `%gs` and `pop`;
  `movabsq 0x100000000, %rax` loads the address as a number, `movabsb %al, address` becomes an
  immediate move, and `movq 0x123456789a, %rax` cuts the address.
- **Reduced**: the lines above.
- **Root cause**: the encoders took a register's number without its class, and `movabs` had the
  form with an immediate alone.
- **Why nothing caught it**: compilers do not write these; `vtest asm-random` neither.
- **Fix and test**: the commit that adds this entry; `vas-obj/x86-absolute-moves.s` (clang's
  object) and `x86-err-absolute-moves.s` fail without the fix.
- **Class**: a new one: an operand's kind is not checked before its number is used.
- **Structure**: a register operand gives its number only to who asks for its class.

### 2026-12-24 C++ ignores the pragmas that name symbols
- **Symptom**: C++, both analyses: `#pragma GCC visibility push(hidden)`, `#pragma weak` and
  `#pragma redefine_extname` changed nothing.  A shared library exports what it hides, a weak
  function clashes or fails to link, a renamed one calls the old name.
- **Reduced**: `#pragma GCC visibility push(hidden)`, `void f() {}`: `f` has default visibility.
- **Root cause**: the C++ preprocessor knew the pragmas, so that nothing warned about them, but no
  phase after it was told.
- **Why nothing caught it**: only the C files of `vtest pic` have the pragmas; no program's own
  output shows a symbol's visibility.
- **Fix and test**: the commit that adds this entry; `cxx/run/pragma-visibility-weak-extname.cpp`
  (its symbols are clang's) and `diag/cxx-pragma-visibility-weak.cpp` fail without the fix.
  `#pragma weak a = b` is refused, as the `alias` attribute is.
- **Class**: a new one: the front end accepts a construct it does not implement.
- **Structure**: a pragma is either acted on, refused, or in the list of those that are known to
  mean nothing here; "known" alone silences the warning only.

### 2026-12-24 A program with an ifunc prints garbage (x86-64)
- **Symptom**: x86-64, `vlink`: a call of a function with the `ifunc` attribute, or its address,
  is the resolver's.  glibc's own are not concerned in a dynamic program (`ld.so` resolves them);
  a static one did not link.
- **Reduced**: `int f(int) __attribute__((ifunc("choose")));` called from `main`.
- **Root cause**: entries that the start-up code fills in (`R_*_IRELATIVE`) were written for arm64,
  in arm64's directory; x86-64's relocation code took the symbol's value as an address.
- **Why nothing caught it**: the test was named `ifunc.aarch64.c` and the static mode excluded on
  x86-64, for this gap.  The gap was known, the link did not say so.
- **Fix and test**: the commit that adds this entry; the entries are the linker's for both CPUs
  (`ld/ifunc.cpp`).  `vlink-dyn/ifunc.c` in every link mode, and the static mode of all the
  suite's programs on x86-64.
- **Class**: a new one: a symbol type the linker does not implement for a target is taken for a
  function.
- **Structure**: a linker's switch over symbol and relocation types with no default: what a target
  lacks is an error.

### 2026-12-24 The x86-64 assembler cuts what does not fit
- **Symptom**: `addq $4294967296, %rax` adds 0; `movq 4294967296(%rbx), %rax` reads `(%rbx)`;
  `pushw $1` pushes 8 bytes.  Assembler sources and inline assembly.
- **Reduced**: the lines above.
- **Root cause**: the encoder writes the low bytes of an immediate or displacement and never asked
  whether the rest was its extension; `pushw` and `popw` lacked the operand-size prefix.
- **Why nothing caught it**: the suites compare what compilers write, which always fits;
  `vtest asm-random` takes values that fit.
- **Fix and test**: the commit that adds this entry; `vas-obj/x86-immediate-range.s` (clang's
  object) and `x86-err-immediate-range.s` (the lines clang rejects) fail without the fix.
- **Class**: a new one: a narrowing without a check.
- **Structure**: one function that writes a field takes the value whole and fails when it does not
  fit, so that no form can leave the check out.

### 2026-12-24 `#embed` cuts a long prefix or suffix
- **Symptom**: C23: with a `prefix()`, `suffix()` or `if_empty()` of more than 256 tokens the array
  is short; with a malformed parameter it lacks the file, and no error says so.
- **Reduced**: `prefix(` and 300 numbers `)`: 128 of them are in the array.
- **Root cause**: the tokens went into an array of 256 on the stack, and the loop stopped when it
  was full; a parameter that did not parse returned as if there were no directive.
- **Why nothing caught it**: the tests' lists have one or two elements.
- **Fix and test**: the commit that adds this entry; `vcc/embed_long_parameters.c` and
  `diag/embed_parameters.c` fail without the fix.
- **Class**: a new one: a fixed-size buffer whose end is not an error.
- **Structure**: `EmbedList` grows.  Elsewhere: an array with a bound reports when it is full.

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

### 2026-12-24 A returned structured binding is moved out of its object (sema)
- **Symptom**: `for (auto &[k, v] : map) if (k == key) return v;` leaves an empty string in the map; the
  same for `return a;` and `throw a;` after `auto &[a, b] = object;`.  Every level and target; only
  sema, the default analysis copies.
- **Reduced**:
  ```cpp
  std::string first(Pair &p) { auto &[a, b] = p; return a; }   // p.a is empty afterwards
  ```
- **Root cause**: sema holds a structured binding as a variable with a `binding()`.
  `is_implicitly_movable` asked for a variable of automatic storage duration and got one; the name is of
  a part of an object, which may be anyone's ([class.copy.elision]/3 has variables only).
- **Why nothing caught it**: the tests of structured bindings return scalars or look at the binding, not
  at the object after a return.
- **Fix and test**: `cxx/run/dcl.struct.bind-returned-not-moved.cpp` (without the fix: exit code 1).
- **Class**: a new one, an entity of another kind that answers as a variable.
- **Structure**: a structured binding as a declaration kind of its own, so that `as_variable()` gives
  none and each rule for variables has to say whether it takes one.

### 2026-12-24 A condition of unsigned lanes never chooses (sema)
- **Symptom**: `m ? a : b` with an `ext_vector_type` condition of unsigned lanes gave `b` in every lane.
  In whole registers at every width, lane by lane for lanes of 8 and 16 bits; only sema.
- **Root cause**: the sign bit was asked for as "less than zero" in the lane's own, unsigned type; lane
  by lane, a narrow lane was loaded zero-extended and then compared as signed.
- **Why nothing caught it**: the tests' conditions were results of comparisons, whose lanes are signed.
- **Fix and test**: `cxx/run/vector-select-by-sign-bit.cpp` (without the fix: exit code 1), all widths,
  2 to 16 lanes; also run on arm64.
- **Class**: a fact kept in a type that a later step reads for another purpose.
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

### 2026-12-24 A vector condition chose bits, and was evaluated twice (default C++ analysis)
- **Symptom**: `m ? a : b` with vectors mixed the bits of `a` and `b` unless every lane of `m` was 0
  or -1, and a call in `m` ran twice.  Every level, x86-64 and arm64; not sema.
- **Reduced**:
  ```cpp
  typedef int I4 __attribute__((ext_vector_type(4)));
  I4 pick(I4 m, I4 a, I4 b) { return m ? a : b; }   // m[0] = 1, a[0] = 1, b[0] = 5: gave 5
  ```
- **Root cause**: analysis built the tree of `(m & a) | (~m & b)`, with the node of `m` in it twice.
  That is right for the result of a vector comparison, whose lanes are masks, and for nothing else:
  a lane of an extended vector chooses by its sign bit, of a GNU vector by being not zero.
- **Why nothing caught it**: `cxx-sema` compares types and accepted programs, not values; the run
  tests' conditions were all comparisons.  `dump/tree-check.h` accepts a node with two parents.
- **Fix and test**: `Emitter::vector_select`, `cxx/run/vector-conditional-lanes.cpp` (without the fix:
  wrong lanes, and the integer condition of `float` operands is refused).
- **Class**: a new one, an operator lowered by an identity that needs a fact about its operand which
  nothing checks.
- **Structure**: one operation for the select, as sema has (`VectorOperator::Select`), with the
  meaning of the condition decided where it is lowered; a check that no node of the tree has two
  parents would have made the second evaluation loud.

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

### 2026-12-24 A class with a `<1 x double>` is passed in registers (sema)
- **Symptom**: none in a project; found while moving a test of what sema refuses.  x86-64
  Linux, `-fsema2`, every level: the callee read the arguments after the class from the wrong
  registers when clang or GCC compiled the other side.
- **Reduced**: `typedef double D __attribute__((vector_size(8))); struct S { D d; long n; };
  int h(S, int k) { return k; }` read `k` from `esi`; clang passes `S` in memory, `k` in `edi`.
- **Root cause**: the shared rules refused such a field by its lane's type, but both front ends
  describe every vector as lanes of 64-bit integers.  The first front end had a check of its own
  before that; sema had none, so the rules' refusal could not be reached.
- **Why nothing caught it**: the ABI tests are built with the default analysis, and no class in
  them had this vector.
- **Fix and test**: the commit that adds this entry; the field is of class MEMORY in both front
  ends.  `cxx/abi/vector_unions` has the classes (refused before by the default analysis).
- **Class**: B.
- **Structure**: one description of a class's fields for the calling convention, made by the
  shared part from what a front end says of each type.

### 2026-12-24 A member's `vector_size` after its name is dropped
- **Symptom**: SIMDe in WebKit did not compile where such a member was subscripted; where it was
  not, the class had the scalar's size and layout.  Every target and level.
- **Reduced**: `struct S { int v __attribute__((vector_size(16))); };` had `sizeof(S) == 4`.  The
  same with `mode`.
- **Root cause**: the attributes that give a declarator its type were applied to variables,
  parameters and typedefs, each by its own code; the code for non-static data members read past
  them.
- **Why nothing caught it**: the tests put the attribute in a typedef, as the intrinsics' headers
  do, and an attribute that a declaration ignores is not reported.
- **Fix and test**: the commit "vector_size and mode of a member's declarator give it its type";
  `cxx/run/member-vector-size.cpp` fails without it.
- **Class**: B.
- **Structure**: an attribute that changes a type is an error where it is not applied.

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

### 2026-12-24 new without an initializer does not call a constructor template
- **Symptom**: none in a project; a test written for sema returned the wrong value with the
  old analysis.  Every level and target.
- **Reduced**: `struct P { int one = 1; template <class T = int> P(T = 0) {} };`, then
  `(new P)->one` is what the memory held; `new P[2]` too.  `new P()` and `P p;` were right.
- **Root cause**: `new_expression` took a class that declares no constructor other than
  templates for one without constructors, whose default-initialization does nothing.
- **Why nothing caught it**: the tests of constructor templates make variables, or give the
  new-expression an initializer.  Fresh memory is often zero, so a member without an
  initializer looked right.
- **Fix and test**: `cxx/run/expr.new-default-constructor-template.cpp` (without the fix: exit 1).
- **Class**: B (each form that makes an object decides by itself whether there is a constructor).
- **Structure**: one function that says what default-initialization of a type does.

### 2026-12-24 An element without an initializer does not call a constructor template
- **Symptom**: none in a project; found in the review of #1592.  Every level and target.
- **Reduced**: `struct T { int a = 1; template <class U = int> T() {} }; struct M { T t; int q; };`:
  `M x{}` left `x.t.a` 0; `T y[2] = {}`, `new M{}`, a base T and `m{}` in a mem-initializer too.
  With `-fsema2`, `struct K { V v; K() {} }` where V has only `template <class... A> V(A...)`
  did not construct `v`.
- **Root cause**: as the entry above: the initializer asked for a declared constructor, which a
  template is not.  sema counted a parameter pack as an argument the constructor needs.
- **Why nothing caught it**: the entry above was fixed where it was seen, without asking which
  other forms make an object.
- **Fix and test**: `cxx/run/dcl.init.aggr-default-constructor-template.cpp` (without the fix:
  exit 1, and 12 with `-fsema2`).
- **Class**: B.
- **Structure**: `Class::has_constructors()` is the question; no form reads `first_constructor`.
  An empty base's constructor template (`struct BE : Em { int k; }; BE b{};`), which was left
  out too, is refused as not implemented, as an ordinary one that does something was already.

### 2026-12-24 An implicit assignment operator that overrides is not in the virtual table (sema)
- **Symptom**: none in a project; found in the review of #1581.  With `-fsema2` alone.
- **Reduced**: `struct S; struct A { virtual A &operator=(const S &); }; struct S : A {};`:
  assigning an S through an `A &` ran A's operator.
- **Root cause**: the implicit members are declared when first asked for, after the virtual
  table is laid out, and were never marked virtual.
- **Why nothing caught it**: no test had such a class.  The old analysis refuses it.
- **Fix and test**: refused until it is laid out (#1581),
  `diag/sema-implicit-assignment-overrides.cpp`.  Laid out since 2026-12-29:
  `cxx/run/implicit-assignment-overrides.cpp`.
- **Class**: A (that the class has another virtual function was recorded nowhere).
- **Structure**: the table is laid out of all members, the implicit ones declared first.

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

### 2026-12-24 The stack of a variable length array is not released in a handler (sema)
- **Symptom**: a loop that catches an exception thrown out of a block with a variable
  length array ran out of stack.
- **Reduced**:
  ```c++
  for (int i = 0; i < 200000; i++)
      try { char bytes[i % 7 + 4000]; fill(bytes); /* throws */ } catch (int) {}
  ```
- **Root cause**: `Lowering::unwind_node` left out the entry that restores the stack
  pointer, as an object without a destructor has nothing to do when it is unwound.  That
  is right only when the exception leaves the function.
- **Why nothing caught it**: one pass through the handler works, the stack is merely
  deeper.  `vir-shape/vla-catch-direct.cpp` had the rule, but ran the old analysis alone
  until sema became the default.
- **Fix and test**: `Lowering::handler_around`, `cxx/run/except.throw-vla-stack-released.cpp`
  (without the fix: a segmentation fault).
- **Class**: B (a second lowering of what the first had right).
- **Structure**: shape and run suites run on both analyses while both exist.

### 2026-12-24 Each unit has its own copy of a template's closure variable (sema)
- **Symptom**: a variable whose type is a closure type written in a template was local to
  the object file, so two units that count in it count apart.
- **Reduced**:
  ```c++
  template <int V> struct Holds { static inline auto next = [n = V]() mutable { return ++n; }; };
  int f() { return Holds<3>::next(); }  // _ZN5HoldsILi3EE4nextE: b, clang has V
  ```
- **Root cause**: a closure type was given the function being analysed as its context, also
  when that function only asked for the instantiation of a class or variable.  A closure
  type of an ordinary function is of one unit, and so is a variable of that type.
- **Why nothing caught it**: one unit runs the same either way, and the two symbol lists
  that showed it had been written from sema's own output.
- **Fix and test**: `Context::closure_function` asks the scope,
  `cxx/run/expr.prim.lambda-closure-owner.cpp` (its symbols are clang's; without the fix
  the variables are local).
- **Class**: A (the current function and the current scope can disagree).
- **Structure**: the closure's context follows from its scope alone.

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
  `cxx/run/vector-shuffle-sizes.cpp` (without the fix: 7518 failures).  sema did not have it.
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
  zeros, a null pointer, a counter that starts at 0).  sema's lowering did not have it.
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

### 2026-12-24 A bit-field's store rewrote the member after it (sema)
- **Symptom**: `src/test/cxx/vir-direct/separator.cpp` in `vir-x86`, hidden until the check
  before it was corrected: a volatile bit-field written with four bytes instead of one.
- **Reduced**: `struct { int field : 8; unsigned char neighbour; }`, one thread storing to each:
  the neighbour's stores were lost ([intro.memory]/3: two memory locations).
- **Root cause**: sema's lowering read and wrote a bit-field in the whole unit of its declared
  type, plain ones too.  The old analysis used the bytes that hold the bits (`bit_field_place`).
- **Why nothing caught it**: every program with bit-fields ran in one thread, where rewriting
  the same bytes is invisible.  The one test of the width was behind an outdated refusal.
- **Fix and test**: `Lowering::bit_field_place`; `cxx/thread/intro.memory-bit-field-and-neighbour.cpp`
  (without the fix: fails within milliseconds), `vir-shape/o1-bit-field-bytes.cpp`.
- **Class**: B (a rule the old lowering had was not carried over).
- **Structure**: the access width is the shared builder's `Place` now, for both lowerings.

### 2026-12-24 A surrogate call function called instead of a static operator() (sema)
- **Symptom**: clang's `over.best.ics/p6.cpp`: another symbol was emitted.
- **Reduced**: a class with `static int operator()()` and a conversion to `int (*)()`: `u()`
  called what the conversion returned.
- **Root cause**: overload resolution gave a static operator() no implied object operand, so by
  count of operands it was not viable.
- **Why nothing caught it**: the tests of static operator() had no conversion function.
- **Fix and test**: `OverloadResolution::object_operand`,
  `cxx/run/over.call.object-static-operator-and-surrogate.cpp`.
- **Class**: B.
- **Structure**: none; a rule of [over.match.funcs]/4 missed.

### 2026-12-24 A volatile bit-field accessed in pieces (sema)
- **Symptom**: found in review: a store to a volatile `int a : 24` was a two-byte and a one-byte
  store, a read of `{int a : 3; int b : 10; int c : 7;}`'s c an unaligned load of two bytes.
- **Reduced**: `struct F { int a : 24; }; void f(volatile F *p, int v) { p->a = v; }` on x86-64.
- **Root cause**: the fix of the entry above took a field's own bytes, and a wider unit only where
  the run of bit-fields was itself an integer's size: the padding after it was not used.
- **Why nothing caught it**: the values were right; no test counted a volatile access's pieces.
- **Fix and test**: `sema/lower/bit-field-units.cpp` divides a class's bit-fields as clang's
  accumulateBitFields does; compared with clang's -fdump-record-layouts on random classes (20,000
  fields on x86-64: no difference; arm64: only where clang's container holds a base's member).
  `vir-shape/o1-bit-field-units.cpp`.
- **Class**: A (the width of an access).
- **Structure**: the units have a file of their own, computed once for a class.

### 2026-12-24 A call through *&f<T> named no function there is (sema)
- **Symptom**: found while testing: `(*&s<T>)(t)` in a template called `_Z1sIT_EiS0_`, which no unit
  defines; `(*s<T>)(t)` was an internal error; `*&s<int>` was the pointer, not the function.
- **Reduced**: `template<class T> int s(T); template<class T> int g(T t) { return (*&s<T>)(t); }`.
- **Root cause**: the unary * took the function out of the set of a template-id at once, though its
  arguments were still the template's, and returned what the set named without the indirection.
- **Why nothing caught it**: the spelling is rare; only clang's syntax tests have it.
- **Fix and test**: `sema/rules/expression/expression.cpp`: a dependent set waits as any dependent
  operand, another is resolved in `address_or_indirection`, which then applies the *.
  `cxx/run/indirection-of-template-id.cpp`.
- **Class**: a dependent entity lowered.
- **Structure**: one place resolves the operand of *, as written and as substituted.

### 2026-12-24 A requires-expression with a generic lambda was false in a template (sema)
- **Symptom**: found in review: "is a specialization of", written as a requires-expression that calls
  a generic lambda, chose the other type: `sizeof` was 2 for clang's 16.
- **Reduced**: `template<class F> using G = Choose<requires(F f) { [](auto x) { return x; }(f); }, long,
  char>; template<class T> struct H { G<T> n; char c; };` and `sizeof(H<int>)`.
- **Root cause**: with arguments that are another template's parameters the lambda is made as a pattern,
  but its call operator, a template, had no body: the second substitution failed to deduce its return
  type, which made the requirement false.  The closure also did not keep its class's arguments.
- **Why nothing caught it**: a failed substitution is an answer there, not an error; the tests named such
  an alias with known arguments only.
- **Fix and test**: `LambdaRules::instantiated` makes the body too, `TemplateRules::enclose`
  (`rules/expression/closure-type.cpp`).  `cxx/run/sema-lambda-in-rebuilt-expression.cpp`.
- **Class**: a dependent entity lowered.
- **Structure**: none.

### 2026-12-24 Closures of an inline function that are not one in the program (sema)
- **Symptom**: found in review: two units that call an inline function counted 1 1 2 2 for clang's 1 2 3
  4 at -O2; with clang's objects, a lambda and the one in its init-capture had each other's symbol.
- **Reduced**: `inline int k() { auto l = [](int x = [] { static int n; return ++n; }()) { return x; };
  return l(); }`; `[c = [](int y) { return y; }(1)](int x) { return x + c; }`.
- **Root cause**: a closure in a default argument of a lambda-expression's parameter had no function, so
  it was the unit's own; a lambda-expression was numbered before what its captures and parameters hold.
- **Why nothing caught it**: only two units together show it, and the two numberings are each consistent.
- **Fix and test**: `Context::closures_before`.  `cxx/abi/shared_entities`,
  `cxx/mangle/closure-order-in-inline-function.cpp`, `cxx/run/sema-closures-of-default-arguments.cpp`.
- **Class**: linkage.
- **Structure**: the numbering is one list a function, in clang's order.

### 2026-12-24 A generic lambda of an alias named in a nested template, and a concept with a member's access (sema)
- **Symptom**: found in review: `O<int>::I<int>::a`, whose type is an alias's requires-expression that
  calls a generic lambda, was the type for false; and `Hx<R>`, which asks for a private member, was true
  in a member of R and from then on everywhere.
- **Reduced**: `template<class T> using A = bc<requires(T t) { [](auto a) { return a; }(t); }>;` with
  `template<class T> struct O { template<class U> struct I { A<U> a; }; };`; and `template<class T>
  concept Hx = requires(T t) { t.x; }; class R { int x; public: static int g() { return Hx<R>; } };`.
- **Root cause**: the lambda's `auto` kept the depth it has in the alias, 1, which is `U`'s where it was
  named: `U`'s argument took its place.  Its constraints were read from the alias, with the wrong
  arguments.  A concept was evaluated in the scope that names it, and its answer is remembered.
- **Why nothing caught it**: the tests had one template level, where the depths happen to be right; both
  are silent, a requirement that is false or true.
- **Fix and test**: `Substitution::move_parameters`, `own_pattern` and `Closure::first_level`
  (`rules/expression/closure-type.cpp`); `ConceptScope` (`context/context.h`).
  `cxx/run/sema-generic-lambda-in-alias-of-nested-template.cpp`,
  `cxx/run/sema-concept-has-its-own-access.cpp`.
- **Class**: a dependent entity lowered; an answer that depends on who asks first.
- **Structure**: a closure made in an instantiation keeps the arguments of every template around it.

### 2026-12-24 Lambdas of an alias template: default arguments and `sizeof...` in a nested template (sema)
- **Symptom**: found in review of the fix above: `decltype(O<int>::H<E0>::a)::v` was false where the alias's lambda has a
  default function argument; with known arguments, a capture or a default template argument the compiler stopped with
  "a template's dependent expression lowered".
- **Reduced**: `template<class T> using X = bc<requires(T t) { []<class Q>(Q q, Q r = Q()) { return r; }(1); }>;` with
  `template<class T> struct O { template<class U> struct H { X<U> a; }; };`; and `template<class T> int g() { return X<int>::v; }`.
- **Root cause**: the rebuilt closure counted as a template's by where it was named, not by what it names, and its default
  arguments, `noexcept`, init-captures and `sizeof...(parameters)` were still the alias's, in the alias's depths.
- **Why nothing caught it**: the tests had one shape at a time and were checked with `-fsyntax-only`.
- **Fix and test**: `Closure::pattern_levels`, `Closure::is_known`, `Substitution::levels_left`, `own_defaults`.  `cxx/run/sema-lambda-forms-in-alias.cpp` (every form, argument order and place),
  `cxx/run/sema-lambda-in-alias-named-in-templates.cpp`, `cxx/mangle/lambda-in-signature.cpp`.
- **Class**: a dependent entity lowered.
- **Structure**: a rebuilt closure is instantiated from nothing: all it needs is remade with it.

### 2026-12-25 A generic lambda in a class template's initializer, friend or default argument (sema)
- **Symptom**: found in review: internal error, "a template's dependent expression lowered", on ordinary code.
- **Reduced**: `template<class T> struct A { T t{1}; int k = [this](auto v) { return t + v; }(3); };`; the same in a friend
  defined in the class, a default argument, and a local class of a friend.
- **Root cause**: a closure's operator() is instantiated with the arguments the closure keeps; the class it is written in, whose
  members its body names, was entered only for a member function's.  A friend's befriending class was never asked for.
- **Why nothing caught it**: the tests had them in member functions, in non-templates, or naming `T` alone.
- **Fix and test**: `TemplateRules::enclose(Closure)`, `Function::class_of_instance`.
  `cxx/run/sema-lambda-in-class-template.cpp`.
- **Class**: a dependent entity lowered.

### 2026-12-25 A default initializer's or default argument's lambda made again by each use in a template (sema)
- **Symptom**: found in review: "no matching function for call" for `[this](auto w)` in a member initializer of a local class of a
  template; silent: a static variable of such a lambda was one per use, and its symbol that of a lambda of the function's body, which
  another unit's lambda may have.
- **Reduced**: `template <class T> struct A { int n = [](auto) { static int i; return ++i; }(1); static int f() { return A{}.n + A{}.n; } };`
  and `static int k(int d = [](auto) { ... }(1))` called as `k()` in a member's body.
- **Root cause**: an aggregate's `A{}` and a call in a template's body kept the pattern's default member initializer and default
  arguments as operands; substituting the body made their lambda-expressions again, in the function.
- **Why nothing caught it**: a lambda without state gives the same value each time; no symbol test had an object or call in a template.
- **Fix and test**: `InitializationRules::awaits_initializer` leaves such an object to the instantiation;
  `Substitution::default_argument` takes the called instance's.  `cxx/run/sema-lambda-default-in-template.cpp` counts and compares
  the symbols.
- **Class**: a pattern's expression used for the instance's own.

### 2026-12-25 A late argument's constant built in the register the callee is in (x86-64)
- **Symptom**: found in review: a call through a pointer with 34 `int`s, `123.456` and `7.5f` jumps to the bits of `123.456`.
- **Reduced**: `cxx/run/expr.call-late-register-arguments.cpp`, `full`: 69 other floating constants in the function, then the call.
- **Root cause**: arguments past the allocator's 32 constrained operands are loaded after the callee moved to r11.  A constant the
  function's pool has no room for is built in the lowering's temporary, which is r11 where the allocator has r10.
- **Why nothing caught it**: the test of such calls had one constant, which is in the pool; the allocation check knows no register
  that only the lowering uses.
- **Fix and test**: rax is the temporary while they are loaded.  The checker now also reports such an operand in a register
  (`vir-alloc/call-rest-in-memory.vir`).
- **Class**: a scratch register of the lowering that holds a value.

### 2026-12-25 Empty subobjects of a virtual base that shares its place (sema)
- **Symptom**: found in review: `sizeof` 8 where clang and GCC have 16, and two `E`s at one address; another class 32, not 24.
- **Reduced**: `cxx/run/class.derived-empty-base-of-shared-virtual-base.cpp`.
- **Root cause**: a virtual base that is the primary base of a non-virtual one comes with it, but its empty subobjects were known
  only once the members were placed.  Separately, "an indirect primary base" was asked of each base's chain of primary bases, not
  of every base class subobject.
- **Why nothing caught it**: the layout suites had no `[[no_unique_address]]` member or empty base beside such a base.
- **Fix and test**: `ClassLayout::place_sharing`, `holds_primary`.  300 random hierarchies of 60 classes each have clang's sizes and
  offsets.
- **Class**: ABI layout.
- **Structure**: none known; random class layouts compared with clang's by hand found the second one.

### 2026-12-25 A final function called through a destroyed object's table (sema)
- **Symptom**: WebKit's UI process jumps to address 0 when its first web process object is deleted.
- **Reduced**: `cxx/run/class.virtual-known-overrider-called-directly.cpp`: a destroying `operator delete` of a final class runs the
  destructor, then calls a function of the object, whose table is by then a base class's with a pure function in it.
- **Root cause**: every unqualified call of a virtual function went through the table.  clang calls the function directly, at -O0 too,
  where it or the object's class is final, or the object is named as a variable or member or is a prvalue.
- **Why nothing caught it**: the difference shows only in an object outside its lifetime, which the standard leaves undefined.
- **Fix and test**: `is_known_overrider` in `lower/lowering.cpp`; the test above.  The review found the destructor of a final class
  left out, in a destructor call and in `delete`: `dispatches_destructor`, `cxx/run/class.dtor-final-called-directly.cpp`.
- **Class**: an extension's behaviour programs rely on.

### 2026-12-25 A store through an address computed as an integer is not seen (vectorizer)
- **Symptom**: found by reading SPEC-vir 6.7 against the passes: at `-O2` and `-O3` a load behind a vectorized loop's stores
  gave what was there before them.
- **Reduced**: `loop` of `vcc/integer_address_sums.c`: `*(int *)(A + 4 * i)` with `A` the address of `a` as an integer, running
  on into `b`, and a load of `b[3]` around it.
- **Root cause**: the vectorizer advanced every address with `ptradd`, also `i2p(p2i $a + 4i)`.  A `ptradd` stays in the
  object of its base, a sum of integers does not.  When `i2p(p2i $a)` was folded to `$a`, the stores were `$a`'s alone, and the load of
  `b` left the loop.
- **Why nothing caught it**: the fold runs behind the vectorizer only when factoring changed something; virprove's rules had no loops
  (doc/PLAN-vir-alive2.md, step A2); no run test reached one object from another's address.
- **Fix and test**: `address_advance` adds to the number and makes a pointer of the sum.  `vcc/integer_address_sums.c` fails without the
  fix at `-O2` and `-O3`.
- **Class**: new: provenance made narrower than the source's.
- **Structure**: a proof of each loop pass (A2).

### 2026-12-25 `(long)a + d` is `a`'s address plus d (C)
- **Symptom**: as above, at `-O1`: a store through `(int *)((long)a + d)` that reaches `b` was not seen by the load of `b`.
- **Reduced**: `local` and `global` of `vcc/integer_address_sums.c`.
- **Root cause**: the walker's cast of a pointer to an integer emitted nothing, so the value kept the type `ptr`, and
  `virbuild_bin` takes an addition with a `ptr` for pointer arithmetic.  The C++ builder makes a `p2i`.
- **Why nothing caught it**: at `-O2` other passes happened to run in an order that hid it; the C++ tests take the other builder.
- **Fix and test**: the cast makes the number (`virbuild_number`), and so does arithmetic on a symbol's address.  The same test fails
  without the fix at `-O1`.
- **Class**: new: provenance made narrower than the source's.
- **Structure**: the value's type comes from the source's type, not from how the value was made (PLAN-cxx-vir.md: the walker goes).
- **The review of the fix** found two ways past it: a symbol's address as the *index* of a pointer's sum
  (`(char *)d + (unsigned long)a`), which the builder swapped into `ptradd @a, d`, and one that was in a register already
  (`(u = (unsigned long)a) + d`).  Sums of integers now make both operands numbers, whatever they are, and a pointer's own sums
  have a function of their own (`walk_pointer_offset_t`), where only the index is made one.

### 2026-12-25 Lanes of zeros shifted right become the count (simplifier)
- **Symptom**: `ashr (vsplat 0), 16` of `i32x4` was replaced by 16, a scalar, where a vector was meant: the store of it wrote 4 bytes
  of 16 for 16 of 0.
- **Reduced**: `vir/pass/simplify/change-zero-lanes-shifted.vir`, reduced from one of 60,000 random functions.
- **Root cause**: `zero_lanes_simplify` gives the other operand of `zeros + x`, `zeros | x`, ...; `ashr` came to share their case.
- **Why nothing caught it**: scalars fold before; no C program was found whose vectorized shift has an operand that is zeros only then.
- **Fix and test**: zeros shifted are the zeros.  That test, and `vtest vir-random` now makes such shifts.
- **Class**: a rule for commutative operations used for one that is not.

### 2026-12-25 A type's constant as a pattern never matched (Rust)
- **Symptom**: `match i { I::A => 1, _ => 0 }`, with `const A: I = I(1)` in an `impl I`, gave 0 for `I(1)`, at every level; silent.
- **Reduced**: `in_tuple` of `test/rust/run/pattern-constants.rs`; found by unicode-width's own tests, 12 of which failed.
- **Root cause**: a path to an associated constant is matched as a literal.  `Checker::finish_pattern` lets a literal that is no number
  pass (a string or a float is compared as `==` does), and the lowering then compared the value, an address, with the number 0.  A
  constant outside an `impl` was refused as not supported.
- **Why nothing caught it**: the tests' associated constants were numbers.
- **Fix and test**: `Program::constant_pattern` makes the pattern that the constant's data are, field by field
  (`CrateLowering::pattern_in`); what has none is an error.  The test fails to compile without the fix; with only its associated
  constants it printed wrong numbers.
- **Class**: a case that the checker let through and the lowering took for another.
- **Structure**: `match_pattern` checks that what it compares as a number is one, so that the next such case is an internal error.

### 2026-12-25 A slice shorter than every pattern ends in an illegal instruction (Rust)
- **Symptom**: `match x { b"ab" => 1, [_, ..] => 2 }` of a `&[u8]` was accepted, and `x` empty reached the trap behind the last arm.
- **Reduced**: `test/rust/fail/pattern-coverage.rs`; found by a review of the pattern constants.
- **Root cause**: `length_of` of `exhaustive.cpp` counts a slice pattern's fields, and a byte string has none: it counted as `[]`.
- **Why nothing caught it**: no test had a byte string beside slice patterns.
- **Fix and test**: the search takes `b"ab"` as `[b'a', b'b']` (`CoverageSearch::bytes_of`).  The match is an error (E0004), as with rustc;
  `run/byte-string-patterns.rs` has those that do cover.
- **Class**: two forms of one pattern, of which an analysis knew one.
- **Structure**: `misses` meets only patterns that have been taken apart.

### 2026-12-25 A const parameter as a pattern matches everything (Rust)
- **Symptom**: in `fn f<const N: u8>(x: u8) -> u8 { match x { N => 1, _ => 0 } }`, `f::<1>(2)` gave 1; `A @ 1`, of a constant `A`, made a
  variable `A`.  rustc refuses both (E0158, E0530).
- **Reduced**: `test/rust/fail/pattern-shadowing.rs`; found by the same review.
- **Root cause**: `Checker::check_pattern` asked only whether the name is a constant's or a unit variant's, and made a variable of any other.
- **Why nothing caught it**: the tests had only programs that rustc accepts.
- **Fix and test**: `Checker::shadowed` has what no variable may be called.  Each line of the test was accepted before.
- **Class**: invalid code accepted with another meaning.
- **Structure**: none asked for.

### 2026-12-25 Virtual functions numbered before a base class's were settled
- **Symptom**: `template <class T> struct W : T { virtual int h(); }`, used in `Outer` for a class nested in `Outer` whose covariant
  return type is `Outer`, gave `h` the slot of another function: a call through the base ran `h`.
- **Reduced**: `cxx/run/covariant-return-of-class-around-base.cpp`; found by the review of PR 1673, which introduced it.
- **Root cause**: slots of a class nested in one that is being defined are assigned again when that class has its layout; a class derived
  from it and not nested itself was assigned slots once.
- **Why nothing caught it**: the test had only nested classes.
- **Fix and test**: `Context::slots_awaiting` asks the base classes too.  Without it the test ends in an internal error.
- **Class**: a provisional answer copied as a final one.
- **Structure**: a class awaits one named class, so that each is numbered again only when that one is complete.

### 2026-12-25 `T{}` calls the initializer-list constructor
- **Symptom**: `V v{}` with `template <class... T> V(T...)` or `template <class T = int> V()` and `V(std::initializer_list<int>)` called the
  latter.
- **Reduced**: `cxx/run/empty-list-default-constructor-template.cpp`; found by the review of PR 1673.
- **Root cause**: [dcl.init.list]/3.5 asks for a default constructor; only declared ones were asked for, not a template's specialization.
- **Why nothing caught it**: no test had such a template beside an initializer-list constructor.
- **Fix and test**: `selected_default_constructor`, what overload resolution finds.  The test exits with 1 without it.
- **Class**: a second, narrower answer to a question that has an owner.

### 2026-12-25 An inline asm operand's address is wrong
- **Symptom**: `"m"(t[(g(), 0xfffffff0u)])` was `t-16`; `%H0` of a memory operand was the operand itself, not eight bytes further; `call %P0` of
  a function was `call fn(%rip)`, a call of the address in its code.
- **Reduced**: `cxx/run/asm-memory-constant-offset.cpp`, `asm-shape/x64-asm-symbol-modifiers.cpp`; found by the review of PR 1673.
- **Root cause**: `FunctionBuilder::constant_offset` read an extension's operand as signed; the x86-64 template printer knew neither letter
  for memory.
- **Why nothing caught it**: the subscripts in the tests were signed; letters were tested on registers.
- **Fix and test**: the extension's width and sign; the letters.  Both tests fail without the fix.
- **Class**: a letter that is not known was printed as if it were absent.

### 2026-12-25 `movd %rax, %xmm0` moves 32 bits
- **Symptom**: `movd` and `vmovd` of a 64-bit register dropped the upper half; `vmovd %xmm1, %xmm2` and undefined EVEX forms (a broadcast byte, a
  masked AES round) were encoded.
- **Reduced**: `vas-obj/x86-movd-wide.s`, `vas/x86-refused.s`; found by the review of PR 1673 and by comparing 36,448 forms with llvm-mc.
- **Root cause**: W came from the mnemonic alone; the EVEX table did not say what may decorate an instruction.
- **Why nothing caught it**: the assembler's tests had what is valid, and clang writes `movq`.
- **Fix and test**: MC's rule; `decorations` and `least` in the table.  98 of the 113 lines of `vasm-refused` were accepted before.
- **Class**: operands that are ignored instead of refused.

### 2026-12-25 `let (u, b);`, given values later, drops what was never there (Rust)
- **Symptom**: a crash in the destructor of the old `u` at `u = make();`, at every level.
- **Reduced**: `late` of `test/rust/run/late-and-unsized-patterns.rs`; found by rustc's own `tests/ui/issues/issue-27240.rs`.
- **Root cause**: a `let` without a value made only a variable that is its whole pattern one that has no value yet
  (`FunctionLowering::evaluate_block`).  One inside a tuple pattern was taken to have one.
- **Why nothing caught it**: the tests declared one variable at a time.
- **Fix and test**: `own_bindings` takes whether the variables have their values, and is asked for any pattern.  The test crashed without it.
- **Class**: a case that only the simplest form of a pattern had.
- **Structure**: one function schedules the variables of a pattern, whichever statement they come from.

### 2026-12-25 A pattern on a struct whose last field has no size reads another address (Rust)
- **Symptom**: `let &Foo { a: _, b: ref bar } = f;`, with `f: &Foo<dyn Bar>`, crashed: `bar` was the address of the reference.
- **Reduced**: `main` of the same test; found by rustc's own `tests/ui/dst/dst-field-align.rs`.
- **Root cause**: `match_pattern` added a field's offset to the address it was given, which for a type without a size is where a
  reference to it is; the last field's offset depends on the alignment the table says besides.
- **Fix and test**: the fields of such a type are found by `field_of`, as an expression's are.  The test crashed without it.
- **Class**: an address of two meanings, of which a function knew one.
- **Structure**: none asked for: `Reached` in place of the address would keep the two apart.

### 2026-12-25 A temporary of which one field is read is never dropped (Rust)
- **Symptom**: `match D(3).0 { n => .. }`, `if let 6 = make(6).0` and `let 7 = make(7).0 else ..` did not run the destructor of
  the `D`, at every level.
- **Reduced**: `test/rust/run/drop-read-field.rs`; found by rustc's own `tests/ui/let-else/let-else-temporary-lifetime.rs`.
- **Root cause**: looking up what owns a place (`FunctionLowering::owned_place`) made the temporary's field a part of its own, as
  if something could move out of it.  A value with parts is dropped part by part, and its own destructor was left out.
- **Why nothing caught it**: the tests moved a part out of a temporary, which only a type without a destructor allows, or read it
  as an operand.
- **Fix and test**: a type with a destructor has no parts when it is looked up.  The test failed without it.
- **Class**: a question that changes what it asks about.
- **Structure**: parts are made where a move is planned, and only looked for elsewhere.

### 2026-12-25 Of three impls the most general one's function is called (Rust)
- **Symptom**: `a.iter().zip(b).zip(c)` panicked with 1.97's library: "Always specialized".
- **Reduced**: `test/rust/run/iterator-zip-nested.rs`; found by rustc's own `tests/ui/let-else/let-else-drop-order.rs`.
- **Root cause**: a matched impl had room for one more general impl, and the last that fitted was kept.  `Zip` has three in a row,
  and the function is in the middle one.
- **Why nothing caught it**: no test zipped twice; 1.49's library has two.
- **Fix and test**: all of them are kept, from the most special to the most general.  The test failed without it.
- **Class**: a list kept as one element.
- **Structure**: none asked for.

### 2026-12-25 A panic among operands drops them after the temporaries (Rust)
- **Symptom**: `(D(4), &D(5), D(6), &D(7), panic!())` dropped 7, 6, 5, 4; rustc 6, 4, 7, 5.
- **Reduced**: `test/rust/run/drop-order-chains.rs`; found by rustc's own `tests/ui/mir/mir_drop_order.rs`.
- **Root cause**: the landing pads (`FunctionLowering::unwinds_to`) followed the order in which values were made, where
  `drop_scheduled` follows their scopes.
- **Why nothing caught it**: the tests of unwinding had operands or temporaries, not both.
- **Fix and test**: the pads are in the order of the scopes.  The test failed without it.
- **Class**: one order decided in two places.
- **Structure**: one function gives the order, for both.

### 2026-12-25 A call through an object of a supertrait it has twice calls the first one's function (Rust)
- **Symptom**: with `trait Both: Gives<u8> + Gives<u16>`, `let x: u16 = both.give();` called `Gives<u8>`'s function.
- **Reduced**: `test/rust/run/upcast-again.rs`, `large` left out; found by writing that test.
- **Root cause**: `FunctionLowering::call_dispatched` found the table's slot by the trait's function alone, though the table has
  one for each instance of the trait.
- **Why nothing caught it**: rustc's tests with a supertrait twice convert the object first, which was refused.
- **Fix and test**: the slot is that of the same arguments; several that fit and none that is the same is an error.  The test
  failed without it.
- **Class**: a key that leaves out the arguments.
- **Structure**: tables are looked up by definition, never by `Function`.

### 2026-12-26 A constant behind a reference is gone when the function returns (Rust)
- **Symptom**: a function returned a pointer to its dead frame, silently, for `&((None::<D>, 4).0, 7)` and
  `&{ K }`, where `D` has a destructor.
- **Reduced**: `test/rust/run/promoted-parts.rs`; found by a review of the front end's first version.
- **Root cause**: `CrateLowering::is_promotable` asked whether the type may have a destructor, where Rust asks whether the value has
  one; what it did not promote became a temporary, and nothing said that a reference to it was returned.
- **Why nothing caught it**: references to temporaries were not checked at all, so a wrong answer looked like any other temporary.
- **Fix and test**: a part and a block's value are promoted as the value they are, and the borrow checker (`loans.cpp`) refuses a
  returned reference to a temporary (E0515), promoted or not.  The test failed without it.
- **Class**: a check left out where the code relies on it.
- **Structure**: what the lowering promotes is what the borrow checker takes as static: both ask one function.

### 2026-12-27 Two variables of a coroutine's loop have one place in its frame (Rust)
- **Symptom**: an `async` block or coroutine whose loop is gone on with (`continue`) out of a block with a variable of its own
  wrote that variable over one of the loop's body: a double free, or the other one's value.  At every level.
- **Reduced**: `test/rust/run/coroutine-jumps.rs`, `test/vir/coroutine/loop.vir`; found by the review of #1733.
- **Root cause**: `coroutine_split()` took a call that is given a slot which *may* be in use already for one that does not begin
  its use, since a destructor behind a flag looks so.  The front end ended slots only where a block is left at its end, so at the
  loop's start both variables might be in use, and no use of either was the first.
- **Why nothing caught it**: `coroutine-frames.rs` has loops and jumps, none with a second variable that `continue` leaves; it
  needs the library of 1.97, too, which CI does not have.
- **Fix and test**: the split computes what *certainly* is in use, for each value of a flag by itself, and only such a slot is
  not begun by a call: it relies on no `memset` for being right.  `continue` and `break` end the slots, for smaller frames.  The
  program failed without the first, and 2083 random `async` functions agree with rustc (the compiler before it: 58 of 60).
- **Class**: a fact that holds on some ways used as if it held on all.
- **Structure**: what an analysis assumes of its input is checked or not needed: "may" facts never take a conflict away.

### 2026-12-27 `become` with arguments in memory is a common call (Rust)
- **Symptom**: a tail call with a structure passed in memory, or with more than six argument pieces, used the stack for each
  call: a recursion that is a loop overflowed it.
- **Reduced**: `test/rust/run/tail-calls.rs` (`many`, `swaps`); found by the review of #1733.
- **Root cause**: `FunctionLowering::call` left the mark off where it thought that the back end could not jump, and said nothing.
- **Why nothing caught it**: the tests of `become` had few arguments, all in registers.
- **Fix and test**: x86-64 System V's lowering puts them where the caller's own arguments are, which take as much; elsewhere it is
  an error.  The test overflowed the stack without the fix.
- **Class**: a refusal that became a silent fallback.
- **Structure**: a construct that asks for a guarantee gets it or an error, never the call without it.

### 2026-12-27 What is left of an array is dropped from its first element on (Rust)
- **Symptom**: `let [_, y, _, _] = x;` dropped elements 0, 2, 3 of `x`; rustc 2, 3, 0.  An arm's variables were dropped before what
  its guard's `let` had made, too, though they are declared before it.
- **Reduced**: `test/rust/run/drop-array-rest.rs`; found by rustc's own `tests/ui/drop/or-pattern-drop-order.rs` and `if-let-guards.rs`.
- **Root cause**: `FunctionLowering::drop_parts` took an array for a struct.  rustc drops the elements that are moved alone, and the
  runs between them, from the last to the first, and a run's elements in their order.
- **Why nothing caught it**: the tests of moved elements had one element left, or a tuple.
- **Fix and test**: the order is rustc's, and a guard's values are scheduled behind the arm's.  The test failed without it.
- **Class**: an order taken for granted, where the reference does not specify it.
- **Structure**: none asked for.

### 2026-12-27 A closure does not have a variable that it only names, before 2021 (Rust)
- **Symptom**: `let c = move || { let _ = x; };` in edition 2018 left `x` outside, so that it was dropped at the end of its block
  and not with `c`.
- **Reduced**: `test/rust/run/named-in-closures.rs`; found by rustc's own `tests/ui/closures/2229_closure_analysis/issue-90465.rs`.
- **Root cause**: the rule of 2021 (a place that nothing looks at is not captured) was used for every edition.  Until 2021 a
  closure has each variable that it names, behind those that it uses.
- **Why nothing caught it**: the tests of captures are of edition 2021, and those of 2018 have no variable that is only named.
- **Fix and test**: `CaptureWalk::mention`.  The test is refused without it; its first closure alone prints another order.
- **Class**: an edition's rule used for another.
- **Structure**: none asked for.

### 2026-12-26 A library keeps calling its own version of a function the program replaces (vlink)
- **Symptom**: `vlink`, dynamic executables on x86-64 and arm64: a program's `operator delete(void *)` is not
  called by libstdc++'s sized form, so memory from the program's allocator reaches the library's `free`.  The
  same for any function or object that the program and a shared library both define.
- **Reduced**: `test/vlink-dyn/interposed_operator_delete.cpp`; found by the review of #1724.
- **Root cause**: an executable's `.dynsym` had the definitions that a shared object leaves undefined, not those
  it defines too, which its own calls reach through its PLT.  lld exports both.  The archive rules had the same
  view: a library's reference extracted no member, and its definition did not take an archive's place.  And a hidden
  reference, which only this link may satisfy, was bound to a library's definition.
- **Why nothing caught it**: `malloc` was exported, since libgcc_s leaves it undefined.  `vlink-dyn` had
  programs that use a library's symbols, none that replaces one, and nothing compared `.dynsym` with lld's.
- **Fix and test**: the commit that adds this entry; `vlink-dyn/interposed_imported.c`, the `dyn-export-*` cases of
  `vtest vlink-opts` (lld's `.dynsym`) and the reduced program fail without the fix.  `vlink-dyn/interposed_malloc.c`
  passed before it.
- **Class**: a new one: the linker leaves out a symbol that another module needs, and says nothing.
- **Structure**: the link of a new kind is compared with lld's as a list of symbols, not only by running a program.

### 2026-12-27 C on wasm32: a negative integer cast to a pointer is no address
- **Symptom**: `*p == (void *)-1` was false for a `p` that holds all ones, and so was a comparison with `(void *)i` for a negative
  `i`.  wasm32, all levels.
- **Reduced**: `test/vcc/integer_to_pointer.c`; found by GCC's `pr43987.c`.
- **Root cause**: VIR holds a pointer in 64 bits, zero-extended where it has four bytes.  The walker converted the integer to
  the 64-bit word type, which extends its sign.
- **Why nothing caught it**: every other target's pointer is as wide as VIR's; a load and a store of the wrong value are right.
- **Fix and test**: `walk_cast_emit_t` converts to an unsigned int first.  The test prints zeros without it.
- **Class**: a value wider than its type, whose upper half two makers fill differently.
- **Structure**: VIR would have a pointer type of the target's width, or the verifier a rule for the upper half.

### 2026-12-27 wasm32: a jump to a function that reads the caller's frame
- **Symptom**: with `-mtail-call`, a function that stored a local's address through a copy of a pointer (`memcpy`, a class of one
  pointer) jumped to a callee that reads the local.  wasm32, `-O1` and `-O3`.
- **Reduced**: `test/cxx/run/sibling-calls-references.cpp` (`neg_bytes`, `neg_object`).
- **Root cause**: `virbuild_tail_call_scan` follows an address stored in the frame through loads of 64 bits and more only.  A
  pointer of four bytes is loaded as an `i32`.
- **Why nothing caught it**: no target had pointers of four bytes.
- **Fix and test**: an `i32` load counts on wasm32.  The test prints -2 for the two cases without it.
- **Class**: a pass that knows a pointer by its width.
- **Structure**: the same as the entry before.

### 2026-12-27 WebAssembly: the C library's sqrt calls itself without end
- **Symptom**: `sqrt`, `floor`, `rint` and the like overflowed the stack.  wasm32 and wasm64, all levels, wherever the library
  is Emscripten's compiled by v++, whose `sqrt` is `return __builtin_sqrt(x);`.
- **Reduced**: `test/asm-shape/wasm-math-builtins.c`; found by SQLite's `fuzzcheck` on its eighth database.
- **Root cause**: a call of `__builtin_sqrt` was lowered as a call of the library's function, and made the instruction only
  where the callee was a symbol, the unit did not define the function and -fno-builtin was not given.  The builtin has none of
  these conditions: they are those of the plain name.
- **Why nothing caught it**: the suites link Emscripten's library as clang compiled it, where the extra call is right and slow.
- **Fix and test**: `math_instruction` (`arch/wasm/vir/calls.cpp`) asks them of the plain name alone, and C++ keeps the
  builtin's name under -fno-builtin.  The two `asm-shape` tests find a call without it.
- **Class**: two things under one name: the builtin and the library function it falls back to.
- **Structure**: a VIR operation for each rounding function and the square root, which both front ends make of the builtin.

### 2026-12-27 C on x86-64: a function that reads FLT_ROUNDS is not in the object
- **Symptom**: a C function with `__builtin_flt_rounds()` was left out of the object without a message and with exit status 0;
  the program did not link.  x86-64, all levels.  (On WebAssembly it was an error, in C++ too.)
- **Reduced**: `test/vcc/flt_rounds.c`; found by CPython's `PyFloat_GetInfo`.
- **Root cause**: `virbuild_flt_rounds` gave up on x86-64 with the reason that says the walker has reported an error.  Nothing had.
- **Why nothing caught it**: the test of the builtin is C++, whose lowering is another; the driver believes the reason.
- **Fix and test**: the walker reads the x87 control word, as the C++ lowering.  The test does not link without it.
- **Class**: a failure that is not said.
- **Structure**: the reason `emitter_error` is given by the function that reports the error alone; `unit-emit.cpp` is now its
  only user.

### 2026-12-27 WebAssembly: a widened NaN loses its sign
- **Symptom**: `float("-nan")` was positive in CPython.  wasm32 and wasm64, -O2 and -O3.
- **Reduced**: `test/vcc/nan_negated.c`; found by `test_float` and `test_decimal`.
- **Root cause**: `simplify` makes the negation of a widened float the widening of the negated float.  WebAssembly gives the NaN
  that `f64.promote_f32` makes any sign, so the negation has to be the last of the two.
- **Why nothing caught it**: the VIR interpreter, which the pass is compared in, widens as the hosts do.
- **Fix and test**: `float_sign_narrow` leaves WebAssembly alone, and a quiet NaN's widening is folded with its sign and
  payload on every target.  The test exits with 1 without it.
- **Class**: an operation of VIR whose result a target leaves open.
- **Structure**: SPEC-vir.md says of each operation what it does with a NaN's sign; `fext` keeping it is what the pass assumed.

### 2026-12-27 WebAssembly: a used array is dropped by the linker
- **Symptom**: a function written with Emscripten's `EM_JS` was an undefined symbol of the link.
- **Reduced**: `test/driver/link-wasm.c`; found by CPython.
- **Root cause**: two.  `__attribute__((used))` on WebAssembly has to mark the section and the symbol for the linker, as clang
  does; the header writer of that target did not look at it.  And `vlink` defines `__start_NAME` after it has marked the live
  symbols, so one that only the command line exports was not live.
- **Why nothing caught it**: no suite links a symbol that nothing names, and `vlink`'s cases had no section with such a name.
- **Fix and test**: `sym_header_wasm` and `exported_symbol_mark`; `driver-link-wasm32-run` and `vlink-wasm`'s
  `export-section-bounds` fail without them.
- **Class**: an attribute that one target's writer leaves out in silence.
- **Structure**: one list of what a symbol's header says, which every target's writer answers.

### 2026-12-27 WebAssembly: C++ passes a record of one int as an i64
- **Symptom**: calls between C and C++, or with code clang compiled, had two types for one function: `unreachable` at the call.
  A record whose only member is an integer of at most four bytes was an i64, one of a pointer (wasm32) an address, one of an
  `__int128` an address.  wasm32 and wasm64, every level.
- **Reduced**: `test/cxx/run/record-of-one.cpp`; found by the linker's warnings in Skia (wuffs is C with a C++ side).
- **Root cause**: the size of a register group is rounded up to words, which on WebAssembly decides the type; and a pointer's
  size was taken as 8.
- **Why nothing caught it**: the C++ suites compile both sides with the same rules, and the C front end has its own.
- **Fix and test**: `PassingRules::aggregate` gives the exact size, the target's pointer and the two words.  The test does not
  load without it.  30 record shapes were compared with clang's `.functype` once, at both widths.
- **Class**: two front ends with one ABI written twice.
- **Structure**: one set of passing rules for C and C++; `cxx-run-units` with a C unit for each kind of record until then.

### 2026-12-28 WebAssembly: memcpy is called as a function without a result
- **Symptom**: a C++ program that says `__builtin_memcpy_inline` stopped at an `unreachable`.  wasm32 and wasm64, `-O0`; at
  the other levels a copy of a constant size was no call.
- **Reduced**: `test/cxx/run/gnu-builtin-library-functions.cpp`; found by `cxx-run --target wasm32 -O 0`.
- **Root cause**: the builtin's type has no result, the call is `memcpy`'s, and WebAssembly's linker puts a trap where a
  call and its function differ in type.
- **Why nothing caught it**: on a machine with registers a result nobody reads is no difference.
- **Fix and test**: `call_lower` gives such a call `memcpy`'s result and drops it.  The test traps without it.
- **Class**: a builtin lowered to a library function of another type.
- **Structure**: the type of each library function the lowering may call, beside its name, for every target.

### 2026-12-28 `naked` functions have a frame
- **Symptom**: `__attribute__((naked))` was taken without a word and ignored in C, on x86-64 and arm64: the body's assembly ran
  behind a prologue, so its own return went to a saved register, and an argument on the stack was read from the wrong place.
- **Reduced**: `test/vcc/naked.c`, `test/cxx/run/naked-function.cpp`; found by libunwind's `unw_resume.pass.cpp`.
- **Root cause**: the attribute was in the list of those known and in no code.
- **Why nothing caught it**: the kernel's arm64 code writes such functions in assembly files, and no suite has one.
- **Fix and test**: the function is lowered to its assembly alone, with no frame, saved register or parameter; a body of
  anything else is an error, as clang's.  Both tests stop or fail at every level without it.
- **Class**: an attribute that is accepted and does nothing.
- **Structure**: the attributes taken and ignored are one list, each with the reason why that changes no result.

### 2026-12-28 `-fno-sized-deallocation` and `-fno-aligned-allocation` change nothing
- **Symptom**: a program compiled with them still called `operator delete(void *, size_t)` and the aligned functions; and with
  `-fsized-deallocation` in C++11 it did not.
- **Reduced**: `test/cxx/run/allocation-options.cpp`, `allocation-options-none.cpp`; found by libc++'s `libcpp_deallocate.sh.cpp`.
- **Root cause**: the driver passes an option it does not know in silence.
- **Why nothing caught it**: every suite compiles with the edition's own rule.
- **Fix and test**: both are options of the front end, with the feature-test macros they define or take back.  The tests return 1
  or do not compile without it.
- **Class**: an option that is accepted and does nothing.
- **Structure**: an unknown option is an error, as clang's.

### 2026-12-28 A structured binding copies an object of a class not yet instantiated bytewise
- **Symptom**: the clang built by v++ corrupted its heap on nearly every input.  `auto [Tokens, N] = std::move(v.back())` of a
  `std::pair<SmallVector, size_t>` copied the pair's bytes, so the binding pointed into the element that was then removed.
  Every level.
- **Reduced**: `test/cxx/run/sema-copy-completes-class.cpp`; found by building compiler-rt with that clang.
- **Root cause**: a conversion between one class and itself completes no class ([temp.inst]/2: a glvalue does not need it), and
  `class_copy` then asked a class without members whether it is plain.
- **Why nothing caught it**: anything that names the class's object first completes it, as `std::vector`'s own use mostly does.
- **Fix and test**: `class_copy` completes the class before it asks.  The test returns 2 without it.
- **Class**: a question about a class's members asked of an incomplete class, where "none" is an answer.
- **Structure**: `is_plain` and its like answer for a complete class only, and fail on another.

### 2026-12-28 A default member initializer in a nested class is not run
- **Symptom**: the clang built by v++ failed an assertion in `DIExpressionCursor` on inputs with debug information: its two
  iterators, null by their initializers, were never set.  Every level and target.
- **Reduced**: `test/cxx/run/sema-nested-default-member-initializer.cpp`; found by building compiler-rt with that clang.
- **Root cause**: `A() = default` cleared the class's "default constructor is not trivial", which the initializer written before it
  had set.  Analysing the initializer set it again, but in a nested class that is after the classes with an `A` in them are
  complete, and they had copied the wrong answer.
- **Why nothing caught it**: outside a nested class, or with the constructor written first, the answer is right.
- **Fix and test**: `= default` and `= delete` keep what the initializers said.  The test does not compile without it.
- **Class**: a fact recorded as one flag that several declarations write, so that it depends on their order.
- **Structure**: a class's triviality is computed once, from its members, when the class is complete.

### 2026-12-29 A pure function's call is deleted though it makes the result object
- **Symptom**: the clang built by v++ failed assertions in APFloat (`same semantics`), and 667 of LLVM's own tests failed: the
  object a function declared `pure` returns was never made.  `-O1` and up, every target.
- **Reduced**: `test/cxx/run/pure-function-objects-in-memory.cpp`; found by `check-llvm`.
- **Root cause**: "nothing reads the result of a pure call" was asked of the call's value in VIR.  A class returned in memory is
  no value but what the call writes, and an argument passed in memory may be written by the function that owns it.
- **Why nothing caught it**: the change that deletes such calls was tested with functions that return a scalar.
- **Fix and test**: a call with a result or an argument in memory has neither flag in VIR, and a C++ function with a parameter
  that is the caller's object gets neither from the front end.  The test returns 1 at `-O1` to `-O3` without it;
  `test/asm-shape/pure-calls-in-memory.cpp` has the calls.
- **Class**: an attribute of the source language taken for a stronger promise of the intermediate one.
- **Structure**: VIR's verifier refuses a pure or const call whose result is in memory (A5, with this fix).

### 2026-12-29 Before C++17, `throw()` calls std::terminate and not std::unexpected
- **Symptom**: with `-std=c++98` to `c++14` an exception out of a function declared `throw()` never reached the handler
  `std::set_unexpected` had set.  A definition with `throw(T)` was refused.  Every level.
- **Reduced**: `test/cxx/run/dynamic-exception-specification.cpp`; found by libc++'s suite in C++03.
- **Root cause**: `throw()` was read as C++17's, where it is `noexcept`.
- **Why nothing caught it**: the default handler of both ends the program, and no suite sets another.
- **Fix and test**: both have a filter in their landing pads, and `__cxa_call_unexpected` behind it.  The test does not compile
  without it.
- **Class**: a rule of a later edition applied to an earlier one.
- **Structure**: a construct whose meaning an edition changed is a row of `language-features.h`, and the rule asks for
  it (`DynamicExceptionSpecifications`, `calls_unexpected`).

### 2026-12-29 The low half of a 64-bit counter becomes a counter
- **Symptom**: none seen in a program: `(int)i * stride` with a 64-bit `i` kept growing where `i` passes 2^31.  -O1 and up.
- **Reduced**: `test/vir/pass/strided-indexes/keep-never-low-half-of-counter.vir`; found by `virtest --loops`, whose shape
  `strided-index-wide` counted a rewrite where none was expected.
- **Root cause**: `strided-indexes` looked through `ext.4s` without asking whether it extends 32 bits or cuts 64.  The C++
  front end writes a `trunc` in front, which stopped it.
- **Why nothing caught it**: the shape's two numbers were the wrong way round, and its loops run too few rounds to wrap.
- **Fix and test**: `find_product` asks for an `i32`.  The test changes without it.
- **Class**: an extension whose operand is wider than what it extends.
- **Structure**: one reader of "this value is the extension of that one", which has the operand's type in its answer.

### 2026-12-29 A switch over a pointer's bits goes to the wrong cases
- **Symptom**: `d8` never came back from its access check: ten of `mjsunit`'s tests.  x86-64, `-O1` and up; on arm64 the
  allocation check refused the function, at `-O0` too.
- **Reduced**: `test/cxx/run/switch-of-a-pointer.cpp`, `test/asm-shape/{a64,x64}-switch-of-a-pointer.cpp`; found by V8's `mjsunit`.
- **Root cause**: a switch's cases are two words or four, by the type of its selector, and `== I64` was asked in six places.
  The lowerings look through `p2i`, so the selector is a `ptr`: the bounds were read as an `i32`'s and the control-flow
  graph had no edges to the cases.  arm64 always did so, x86-64 since its readers read the pointer too (CA3).
- **Why nothing caught it**: no test switched on a pointer's bits, and `mjsunit` had not been run since that change.
- **Fix and test**: `switch_is_wide` is the one answer, for `ptr` as well.  The tests fail without it.
- **Class**: data whose layout depends on the type of an operand, which a rewrite of that operand changes.
- **Structure**: the width of the cases belongs to the switch, not to its selector.

### 2026-12-29 An inline function written weak is inlined
- **Symptom**: none seen in a program; read in the code.  `inline __attribute__((weak)) int f()` was copied into its
  callers, though another file may define `f` otherwise and the linker takes that one.
- **Reduced**: `test/asm-shape/inline-explicit-instantiation.cpp`; found by asking why V8's getters are calls.
- **Root cause**: "may another definition replace this one" was asked in three places by the flags `inline` and
  `linkonce`, which say when a function is emitted.  So a weak `inline` was a copy of one definition, and an explicit
  instantiation's member, which is one, was not (that half was only slow).
- **Why nothing caught it**: no test had a weak function that is `inline`.
- **Fix and test**: `SymbolInfo::replaceable`, by the COMDAT flag and the attribute as written.  The test fails without it.
- **Class**: a property derived from flags that mean something else.
- **Structure**: one predicate on the symbol, which the front end's facts decide.

### 2026-12-29 C's no_stack_protector is ignored
- **Symptom**: none seen in a program.  A C function with the attribute got a canary under `-fstack-protector`, which one that
  sets the guard must not have.  Every level and target.
- **Reduced**: `test/asm-shape/{a64,x64}-stack-protector-buffers-c.c`; found by comparing with clang function by function.
- **Root cause**: the C front end knew the attribute's name and kept nothing of it.
- **Why nothing caught it**: only C++ had a test of the attribute.
- **Fix and test**: `CcAttributeFlagNoStackProtector`.  The tests fail without it.
- **Class**: an attribute accepted without a word and not carried out.
- **Structure**: an attribute's table row says who reads it, or that nobody does.

### 2026-12-29 The implicit `operator==` of a virtual `<=>` has another place in the virtual table than clang's
- **Symptom**: in a class with a virtual defaulted `<=>` whose implicit destructor overrides that of a base class other than
  the primary one, `operator==` and the destructor had each other's places: `delete` through an object made by clang
  or GCC would compare instead.  Every level; Itanium targets.
- **Reduced**: `test/cxx/run/implicit-virtual-equality-last.cpp`; found comparing `CodeGenCXX/virtual-compare.cpp`'s
  table with clang's.
- **Root cause**: the implicit `operator==` is declared where the `<=>` is written, and the slots were given in the order of
  the class's declarations.
- **Why nothing caught it**: a program all of whose objects are v++'s agrees with itself, and the suites that compare
  symbols do not compare what a table holds.
- **Fix and test**: `assign_vtable_slots` gives it the last slot, behind the implicit destructor's.  The test calls
  the deleted `operator==` without it.
- **Class**: an order that the ABI fixes, taken from the order of the implementation.
- **Structure**: clang's tests of virtual tables compared by the entries of the table, as `cxx-mangle` does symbols.

### 2026-12-28 Rust: a constant reference to a struct that ends in a slice has no length
- **Symptom**: `static A: &Aligned<[u8], u32> = &Aligned { align: [], bytes: *b"..." }` had a length of 0, and one that ends
  in a `dyn Trait` crashed at its first call.  Every target and level; the same in a function's body was right.
- **Reduced**: `test/rust/run/constant-tails.rs`; found by ripgrep's test `f196_persistent_config` (bstr's tables).
- **Root cause**: `write_adjusted` took the length or the table of what the pointer is to, not of the struct's last field.
  A constant that is run had the same fault: `keep` looked for an object only directly behind the pointer, and
  `keep_address` took the struct's size without its tail.
- **Why nothing caught it**: the tests' constants were references to slices and objects themselves.
- **Fix and test**: `Program::reach_tails`, which `unsize` in a body uses too; the run refuses what it cannot make data.
  The test's output differs without it.
- **Class**: one conversion written twice, for a body and for a constant.
- **Structure**: one function that says what a pointer has beside its address.

### 2026-12-28 Rust: `.map(f).collect()` calls itself for ever where `f` returns an `impl Trait`
- **Symptom**: `vec![1u8, 2].into_iter().map(f).collect::<Vec<_>>()` with `fn f(x: u8) -> impl Iterator<Item = u8>` ran out of
  stack; with `zip` or `flat_map` the compiler crashed.  Every target and level; `map(|x| f(x))` was right.
- **Reduced**: `test/rust/run/opaque-callables.rs` and `opaque-iterators.rs`; found by rustc's `impl-trait/example-calendar.rs`.
- **Root cause**: an instance is made with the type behind the `impl Trait`, but what the function gives was still the
  `impl Trait` where a bound asked for it, so no impl was found.  A trait's function without an impl was then taken to be
  called through an object's table, by a function that calls what it stands for: itself.
- **Why nothing caught it**: the tests passed closures, and named functions with a type that is written.
- **Fix and test**: `Program::is_result_known`: after its check, and in an instance made for the function, its result is what
  is behind it.  A call whose impl is not found is an error.  Both tests fail without it.
- **Class**: one type in two forms, and a fallback that stands for a case nobody expected.
- **Structure**: a type for the checker and one for the lowering, so that an opaque one cannot reach the second.

### 2026-12-28 Rust: a closure takes only a part of a `#[non_exhaustive]` enum with one variant
- **Symptom**: `move || match thing { E::One(x, _) => .., _ => .. }` left the rest of `thing` outside, which was dropped at the
  next assignment to it and not with the closure.  Every target and level.
- **Reduced**: `test/rust/run/one-variant-captures.rs`; found by rustc's `partial-move-drop-order.rs`.
- **Root cause**: an enum of one variant was taken not to be asked which it is; one with the attribute is, in its own crate too.
  The same test has `[A as T; 0]`, which dropped an `A` that was never made.
- **Why nothing caught it**: the attribute was read for exhaustiveness only.
- **Fix and test**: `is_apart` asks for it, `is_constant_item` looks behind a cast.  The test fails without each.
- **Class**: an attribute with two meanings of which one was implemented.
- **Structure**: one question, "is the variant read here", for the checker, the borrow checker and the captures.

### 2026-12-28 Rust: `mem::zeroed::<&T>()` and an overflow at the end of a range go on in silence
- **Symptom**: `zeroed` and `uninitialized` of a type that may not have such bytes gave a value (of `!`: an illegal
  instruction), and `(254u8..).next()` panicked one number early, or not at all, by the level instead of by
  `-C overflow-checks`.
- **Reduced**: `test/rust/run/asserted-values.rs` and `ranges-from-the-last.rs` (at `-O2`); found by rustc's
  `panic-uninitialized-zeroed.rs` and `rangefrom-overflow-overflow-checks.rs`.
- **Root cause**: core's `assert_zero_valid` and its like were intrinsics that do nothing, and `overflow_checks` was the same as
  `ub_checks`.
- **Why nothing caught it**: an intrinsic that is left out on purpose looks as one that is done.
- **Fix and test**: `Program::may_be_filled`, by rustc's rule, and an intrinsic of its own.  Both tests fail without it.
- **Class**: an intrinsic mapped to nothing without a word.
- **Structure**: the list of intrinsics says which are left out, so that they can be counted.

### 2026-12-28 Rust: an array that something moves out of elsewhere is dropped in the order of a partly moved one
- **Symptom**: with `match a { [_, _x, _] if guard() => .., _ => .. }` the elements of `a` were dropped last run first, also
  where the guard is always false; and what a destructor's panic left of its value went after the variables around it.
  Every target and level; no value was dropped twice or not at all.
- **Reduced**: `test/rust/run/array-drop-order.rs` and `panic-drop-order.rs`; found by rustc's `if-let-guards.rs`, the panics by
  random programs compared with rustc.
- **Root cause**: whether an array is dropped in parts was asked of the whole function, not of the ways to that drop.  The
  rest of a value was scheduled in the scope of the code, which at a scope's end is outside the variables'.
- **Why nothing caught it**: the tests of partly moved arrays moved on every way there is.
- **Fix and test**: `settle_drops` finds, once the function is made, which flags may be clear at each drop; ways out of the same
  kind to the same place share the answer, as they share the drop in rustc.  Both tests fail without it.
- **Class**: a fact of one point of a function taken for one of all of it.
- **Structure**: drops placed on the graph of the function (`flow.h`), where that question has an answer, not while lowering.

### 2026-12-29 Rust: `-C panic=abort` leaves a program's `#[global_allocator]` out in silence
- **Symptom**: with `-C panic=abort` every allocation was `malloc`'s, and the program's own allocator was never called.
- **Reduced**: `test/rust/run/allocator-without-unwinding.rs`; found by rustc's `no_std-alloc-error-handler-default.rs`.
- **Root cause**: "std's own files are there" was asked by asking whether panics unwind (`Unit::unwinds`), which the option
  makes false too.
- **Why nothing caught it**: the one test of an allocator unwinds.
- **Fix and test**: what is asked for is looked up, and is there or not (`of_allocator`).  The test fails without it.
- **Class**: a flag that stands for another fact, true together until an option was added.
- **Structure**: none; the flag's name says what it is.

### 2026-12-29 arm64: a vector that a call in a `try` returns keeps only its first 4 bytes
- **Symptom**: `V v = f();` where `f` returns a 16-byte vector and may throw, with a landing pad: lanes 1 to 3 were 0 (of
  doubles, half of lane 0 as well).  arm64, every level, C++ and Rust.
- **Reduced**: `test/cxx/run/vector-result-in-try.cpp`; found by `test/rust/run/portable-simd.rs` under qemu.
- **Root cause**: the lowering of `Op::Invoke` moved a floating-point result out of v0 with `fmov`, of an f64 or else of an
  f32: a vector was taken for an f32.  `Op::Call`'s result goes through the move of whole registers.
- **Why nothing caught it**: no C++ test returned a vector from a call that has a landing pad, and the first result often
  stays in v0, where nothing is moved.
- **Fix and test**: the move is of the whole register for a vector.  The test's code has the 4-byte move without the fix at
  every level (looked at in the object file: there is no C++ run time for arm64 here to run it with).
- **Class**: a choice of two that a third type was added to.
- **Structure**: one move of a call's result for `Call` and `Invoke`; both end in the same registers.

### 2026-12-29 Rust: what `pin!` holds in an async function is not kept over an `await`
- **Symptom**: `let a = pin!(n + 1); other().await; *a` read whatever was on the stack by then; a pinned future said that it
  was "resumed after panicking".  With the 1.97 library, seen at `-O0`; at `-O2` the cases tried came out right by luck.
- **Reduced**: `test/rust/run/pinned-across-an-await.rs`; found while making `async-of-another-instance.rs`.
- **Root cause**: `pin!` is `'p: { super let mut pinned = ..; break 'p Pin { .. } }`.  A `break` says that the slots made in
  what it leaves are over, except in a labeled block's own last one.  It asked that of the `break`, not of what is left, so an
  explicit `break 'p` ended the pinned value's slot, and the split of the coroutine left it out of the frame.
- **Why nothing caught it**: the tests of `super let` have no labeled block with a `break` of its own, and those of `pin!`
  poll outside a coroutine, where slots do not end.
- **Fix and test**: no `break` out of a labeled block ends slots.  The test fails without it at `-O0`.
- **Class**: a flag of one node asked of another that has the same name for it.
- **Structure**: the end of a slot belongs to the scope that owns its variable, as its destructor does, not to the jumps out of
  it.

### 2026-12-30 Rust: a closure that captured a value of a generic type never drops it
- **Symptom**: `fn f<K>(k: K) { let c = move || { let _ = &k; }; c(); }` never ran the destructor of `k`; and a type with an
  `impl Drop` of its own that holds a closure over a generic type lost its destructor.  Every level, no message.
- **Reduced**: `test/rust/run/crates-destructors.rs`; found by the tests of `indexmap` and `hashbrown`.
- **Root cause**: whether a type needs dropping was asked while its function was still checked, where a closure's captures
  have the generic parameters' own types.  A parameter needs no drop and meets no bound of an `impl Drop`, and the answer was
  kept in the type, which the code generation read after the parameters had been replaced.
- **Why nothing caught it**: the closures of the tests captured values of types written out.
- **Fix and test**: a closure's captures are asked about as the types that the parameters stand for, and an `impl Drop` is found
  by its type's name alone, as it must be for all of the type.  The test fails without it.
- **Class**: an answer that is remembered longer than what it was derived from holds.
- **Structure**: what is asked before a function's types are final is not kept in the type.

### 2026-12-29 `dynamic_cast` to a reference to a const base class gives one that is not const
- **Symptom**: `dynamic_cast<const Base &>(derived).f()` called `f()` and not `f() const`.  Every level and target.
- **Reduced**: `test/cxx/run/dynamic-cast-qualified-reference.cpp`; found by GCC's `cpp0x/dyncast1.C`, whose static
  assertions failed.
- **Root cause**: a cast to an lvalue reference to the same class or a base was made by binding a reference, whose result has
  the operand's cv-qualifiers.  The casts to an rvalue reference made the type written.
- **Why nothing caught it**: the tests of `dynamic_cast` looked at the address, and GCC's file was among those refused.
- **Fix and test**: both kinds of reference are made as `static_cast`'s.  The test returns 1 without it.
- **Class**: an expression whose type is that of what it was made of, not the one written.
- **Structure**: every cast's result type is checked against the type written, once, where casts are made.

### 2026-12-29 A scalar compare's predicate loses its high bits in an AVX function
- **Symptom**: `_mm_cmp_sd` and `_mm_cmp_ss` with a predicate from 8 to 31 (`_CMP_GE_OS`, `_CMP_EQ_UQ`, ...) gave the answer of
  the predicate's low three bits.  Every level, C and C++.  Without AVX such a predicate was accepted, for the packed compares too.
- **Reduced**: `test/cxx/run/x86-scalar-compare-predicates.cpp`; found by `vtest x86-headers`, the first test of these rows.
- **Root cause**: `cmpss` and `cmpsd` were not in `vexforms.h`, so an AVX function had their legacy encoding, which reads three
  bits of the predicate.  `cmpps` and `cmppd` were there.
- **Why nothing caught it**: a missing row there costs a register copy, not correctness, for every other instruction; and the
  recorded cases of these builtins had small predicates.
- **Fix and test**: the two rows, and a predicate past 7 without AVX is an error, as clang's.  The run test fails without the rows;
  `x86target`'s `compare-predicate-without-avx` has the error.
- **Class**: an instruction whose two encodings do not mean the same, chosen as if they did.
- **Structure**: an instruction with an operand only one encoding can hold names that encoding (open: the encoder reads the
  text and cannot refuse the predicate).

### 2026-12-30 C returns two _Float16 lanes widened on arm64
- **Symptom**: a C function returning `_Float16 __attribute__((vector_size(4)))` (or of `__bf16`) put the second lane in bits 32 to
  47 of `d0`; clang's callers read it from bits 16 to 31.  Every level, arm64 only; two files of vcc's agreed with each other.
- **Reduced**: `test/asm-shape/a64-small-vector-passing-c.c`; found by comparing with clang while C++ got the same rule, for Skia.
- **Root cause**: the rule "LLVM widens the lanes of a small vector" was taken from integers, and applied to every lane type.
- **Why nothing caught it**: the `abi` suite builds both halves with vcc, and its reference runs had no such vector.
- **Fix and test**: halves are returned as one lane's bits.  The test fails without it.
- **Class**: a calling convention checked only against itself.
- **Structure**: one table of the conventions for both front ends (C has its own beside `PassingRules`).

### 2026-12-30 C puts a small vector on Apple's arm64 stack in a whole word
- **Symptom**: a C function for arm64 macOS with a vector of at most 4 bytes on the stack (of `_Bool` too) had it, and what
  follows it, where clang does not: 8 bytes each, clang's 4.  Every level; two files of vcc's agreed with each other.
- **Reduced**: `test/asm-shape/a64-apple-small-vector-passing-c.c`; found by comparing with clang while C++, which refused those of
  fewer than 4 bytes, got the rule (issue 2242).
- **Root cause**: such a vector is classified as a record's bytes, and a record takes whole words on Apple's stack; clang passes
  the vector as an `i32`, which takes 4 bytes there.
- **Why nothing caught it**: as for the entry above; and AAPCS64, which Linux runs, gives every argument a whole word.
- **Fix and test**: `WalkArgument::is_stacked_as_word`.  The test fails without it.
- **Class**: a calling convention checked only against itself.
- **Structure**: one table of the conventions for both front ends (C has its own beside `PassingRules`).

### 2026-12-30 C returns three 1-byte lanes in d0 on arm64
- **Symptom**: a C function returning `char __attribute__((ext_vector_type(3)))` put its lanes in `d0`, 16 bits apart; clang returns
  one each in `w0`, `w1` and `w2`.  Every level, arm64 only (Linux and macOS); two files of vcc's agreed with each other.
- **Reduced**: `test/asm-shape/a64-three-lane-result-c.c`; found by linking vcc's and clang's halves of a program for issue 2242.
- **Root cause**: C keeps such a vector as one of four lanes with the count written beside it (`Ctype::ext`), and the result's
  place was chosen from the four.
- **Why nothing caught it**: as for the two entries above.
- **Fix and test**: `virbuild_result_lane_registers`, the rule `_Bool` vectors of three lanes had.  The test fails without it.
- **Class**: a calling convention checked only against itself.
- **Structure**: one table of the conventions for both front ends (C has its own beside `PassingRules`).

### 2026-12-31 C++ passes small vectors of integers in general registers on Windows x64
- **Symptom**: an `int __attribute__((ext_vector_type(2)))`, and any of 2, 4 or 8 bytes with several lanes, was an argument and a
  result in a general register; clang takes the address of a copy aligned to 16 bytes, and returns it in `xmm0`.  Every level;
  two files of vcc's agreed with each other.  (Those of floating lanes were refused.)
- **Reduced**: `test/asm-shape/x64-windows-small-vectors.cpp`; found by linking vcc's and clang's halves of a program when the
  nightly's `small-vector-arguments` was refused.
- **Root cause**: the rule for a class of at most 8 bytes, the bits in an integer, was taken for vectors; LLVM widens the vector
  to 16 bytes and passes that.
- **Why nothing caught it**: as for the three entries above.
- **Fix and test**: `PassingRules::vector`, and `Lowering::argument_object`, which aligns the copy.  The test fails without it.
- **Class**: a calling convention checked only against itself.
- **Structure**: a run test that links halves of two compilers' making, with the other's object checked in (open).

### 2026-12-31 A mask made in front of a loop is a `test` in the loop's first round only
- **Symptom**: `vtest asm-random`'s seeds 19006582 and 20014754 (#2218) end with a wrong
  value on x86-64 at `-O1` to `-O3`, right at `-O0`: a loop's branch goes the wrong way from
  the second round on.
- **Reduced**: `for (...) { sum ^= f; asm goto(...); odd: for (k...) if (sum & BIT) ...; }`
- **Root cause**: an `and` that only a condition reads is made a `test`, which writes no
  register.  "Only one reader" was counted in the source; the `and` was in the block in front of
  the loop and its reader in the loop, which reads the register each round.  The last record is
  the `and` when block layout puts a copy of both blocks behind a jump, with no label between.
- **Why nothing caught it**: VIR is right all the way (`-fvir-check`, `vir-equiv`); the fold is two
  days old and its shape tests have the `and` and the branch in one block.
- **Fix and test**: `and_made_test` takes a value of the branch's own block only;
  `src/test/vcc/and_test_read_in_loop.c`, seen to fail at `-O1` to `-O3` without it.
- **Class**: A: that a register is read again in a loop is only in the block order.
- **Structure**: a fold that leaves a value unwritten asks the allocator whether the register is
  read after this record, as arm64's folds on records do, not how many readers the value has.

### 2026-12-31 arm64 leaves out a return that many landing pads follow
- **Symptom**: a function's return is missing at `-O1` to `-O3` and control runs on into its cleanup's `_Unwind_Resume`, which
  crashes on what is no exception.  Boost.Atomic's `atomic_ref_api` tests, arm64 only.
- **Reduced**: `src/test/cxx/run/return-before-many-landing-pads.cpp`: ten scopes, each with its landing pad, whose shared
  cleanup only resumes, so that ten labels stand between the return and the function's last few records.
- **Root cause**: `a64_tail_expand` writes the records anew from the end, in place.  Whether a return is the last record was read at
  the records' old places, where the ones already moved had been written: labels up to the old end, so the return was taken
  for the last one, which falls into the shared epilogue.
- **Why nothing caught it**: VIR is right, and the verifiers end there; it takes seven labels in a row behind the return.
- **Fix and test**: the scan reads the moved records.  The test fails at `-O1` to `-O3` without it.
- **Class**: a rewrite in place that reads what it has overwritten.
- **Structure**: a rewrite of the records writes to a list of its own, and the old one stays readable.

### 2026-12-31 `__builtin_clear_padding` leaves the unused bits of a `_BitInt` and of a three-lane vector (#1899)
- **Symptom**: the bytes behind a `_BitInt(37)`'s value and behind the third lane of a
  vector of three keep what was there; C and C++, every level and target.  Two equal
  objects compare different by `memcmp`, as an atomic compare-exchange does.
- **Reduced**: `struct S { _BitInt(37) b; char c; } s; memset(&s, 255, sizeof s);
  __builtin_clear_padding(&s);`: byte 4 is 255, not 31.
- **Root cause**: whatever was no class, array or bit-field was taken to use every bit of
  its size.  x87's `long double` was the one exception known.
- **Why nothing caught it**: the tests had padding between members only.
- **Fix and test**: `object_bits_mark` (`c/builtins-pointer.cpp`) and `object_bits`
  (`sema/lower/builtins.cpp`) mark a `_BitInt`'s width, a vector's lanes and
  (C++) both halves of a `_Complex long double`;
  `vcc/builtin_object_address.c`, `cxx/run/gnu-builtin-clear-padding.cpp`, both seen to
  fail without it.
- **Class**: new: a type's value bits taken from its size.
- **Structure**: the type layout says which of its bits hold the value, beside its size.

### 2026-12-31 C's `__builtin_dump_struct` passes wrong extra arguments, or crashes
- **Symptom**: with five or more arguments behind the printing function the compiler
  writes past an array of its own; with fewer, an argument with side effects is evaluated
  once, where clang evaluates it at each call of the function.
- **Reduced**: `__builtin_dump_struct(&s, show, n++, n++, n++, n++, n++);`
- **Root cause**: a builtin's body was assumed to have at most six arguments, which holds
  for the bodies in the table and not for the one text made for the struct.
- **Why nothing caught it**: the test passed one extra argument, a constant.
- **Fix and test**: `body_call_build` (`c/builtin-body.cpp`) keeps them in a growing list
  and takes arguments that are evaluated wherever the text names them;
  `vcc/builtin_dump_struct.c`, seen to fail without it.
- **Class**: new: a fixed array indexed by a count the source gives.
- **Structure**: `common/`'s arrays check their index; `std::array` with an index of the
  source's is what a source check could refuse.

### 2027-01-01 Strict floating point: `<` is silent for a NaN, and a comparison is made that the source does not make
- **Symptom**: with `-ffp-model=strict`, `-ftrapping-math` or the `FENV_ACCESS` pragma,
  `x < NaN` does not raise "invalid" (#1998), on x86-64 and arm64, C and C++, every level; at
  `-O2` `a < b && b < c` compares `b` and `c` also where `a < b` is false.
- **Reduced**: `feclearexcept(FE_ALL_EXCEPT); r = x < nan; fetestexcept(FE_INVALID)` is 0.
- **Root cause**: VIR had one floating comparison, the quiet one, and called it pure: its
  exceptions were no effect, so if-conversion moved it as it moves an integer's.
- **Why nothing caught it**: no test read the exceptions of a comparison; `vir-equiv`
  compares values.
- **Fix and test**: `fcmp` has the flag `SIGNALS` and the effect `F`;
  `vcc/strict-comparisons.c`, `cxx/run/strict-floating-point.cpp`,
  `asm-shape/{x64,a64}-strict-comparison.c`, all seen to fail without it.
- **Class**: new: an effect of an instruction that its row in the table does not say.
- **Structure**: the interpreter of `vir-equiv` would compare exceptions in a `fenv` function.

### 2027-01-01 Conversions round or raise wrongly where the program reads the environment
- **Symptom**: C's `_BitInt` of more than 128 bits became a `double` rounded to nearest
  whatever `fesetround` said, without "inexact" (#2034); C++'s `long double` to
  `unsigned long` raised "invalid" for values from 2**63 up (#2017).
- **Reduced**: `fesetround(FE_UPWARD); (double)(((unsigned _BitInt(193))1 << 53) + 1)` is
  2**53.
- **Root cause**: the first rounds in integer arithmetic; the second converts both `x` and
  `x - 2**63` and selects, and the one not wanted does not fit.
- **Why nothing caught it**: the tests check values in the default environment.
- **Fix and test**: `bitint_cast_round` (`c/bitint-float-cast.cpp`) lets the CPU round
  where the environment is read, equal to GCC in 5,220 conversions;
  `Lowering::float_to_scalar` subtracts 2**63 or 0 and converts once.  The tests of the
  entry above, seen to fail without it.
- **Class**: new: the floating-point environment as an input and output nobody names.
- **Structure**: none known.

### 2027-01-01 A store that only changes the type of its bytes is dropped
- **Symptom**: memory written as `long`, then as `long long`, read back and stored as
  `long`, reads the first value; x86-64 and arm64, `-O1` and up (#2057).  clang 23 and, from
  `-O2`, GCC 15 get it wrong too.
- **Reduced**: `gcc-dg/torture/pr107115.c`.
- **Root cause**: simplify removes a store of the value a load read from the same bytes.
  It changes no byte, but it gives them the type of its alias tag: without it the last load
  is forwarded from the first store, across one whose tag says it writes something else.
- **Why nothing caught it**: `vir-equiv` interprets memory as bytes, without tags; GCC's
  test found it, and was marked.
- **Fix and test**: `store_is_of_loaded` (`simplify/load-forwarding.cpp`) asks for equal
  tags; `vcc/alias-retyped-store.c`, seen to fail without it, and GCC's test, whose marked copy is gone.
- **Class**: new: a write judged by its bytes alone.
- **Structure**: the interpreter keeps the tag of each byte's last store, and a load of
  another nonzero tag is an error of the pass before.

### 2027-01-01 C++ rounds in the wrong mode, and uses tables that were forbidden
- **Symptom**: in C++, `1.0 / 3.0` under `-frounding-math` is rounded to nearest whatever the
  mode is; `-fshort-wchar` changes the macros and not the type; `-fno-jump-tables`,
  `-fstrict-flex-arrays` and `-ffp-contract` change nothing (#2251).
- **Reduced**: `cxx/run/rounding-math.cpp`.
- **Root cause**: C reads each option where it acts on it; the C++ front end was written
  later with its own constant evaluator and lowering, and did not ask for these.
- **Why nothing caught it**: the option is stored, so nothing said that no one reads it; the
  tests of each were C.
- **Fix and test**: `ImplementationDefinedBehavior` carries them to the analysis, the
  lowering fuses with C's own routine (`gen::fused_sum`), and the switch passes ask
  `PassContext::no_jump_tables`.  `cxx/run/{rounding-math,short-wchar,no-jump-tables}.cpp`,
  `cxx/run/strict-flex-arrays-*.cpp`, `asm-shape/{x64,a64}-fp-contract.cpp` and
  `{x64,a64}-no-jump-tables-*.cpp`; all but `no-jump-tables.cpp`, which checks values alone,
  were seen to fail without it or, on arm64, have an x86-64 twin that was.
- **Class**: new: an option that one of two front ends reads.
- **Structure**: none known.

### 2027-01-01 A `switch` whose cases only return, in a function without a value, gets a return without an operand list
- **Symptom**: at `-O1` and up a function is refused with an internal error, or its `ret` is given whatever values
  stand first in the function's operand table.
- **Reduced**: `void f(int x) { switch (x) { case 0: case 1: case 2: return; } g(); }` once each case is a `ret`
  of its own block (gcc-torture 20090527-1).
- **Root cause**: `switch_replace` (`vir/pass/switch-values.cpp`) made the `ret` with no list when there was no value;
  a `ret` without a value has a list too, of length 0.
- **Why nothing caught it**: C's walker sends every return of such a function to one block, so that the pass saw a join.
- **Fix and test**: the list is always made; `vir/pass/switch-values/change-returns-nothing.vir`, which
  does not verify without it.
- **Class**: an instruction made by hand that leaves out an operand its form needs.
- **Structure**: a `ret` is made by one function of the editor, which takes the values.

### 2027-01-02 A local written after `__builtin_setjmp` has its old value when it returns again
- **Symptom**: in C++ at `-O1` and up, `a = 0; if (!__builtin_setjmp(buf)) { a = 1; jump(); }` leaves `a` 0.
- **Reduced**: `cxx/run/builtin-setjmp-changed-local.cpp`.
- **Root cause**: no edge goes from the call that jumps to the second return, so the slot becomes values, or the store
  one that nothing reads.
- **Why nothing caught it**: C's walker pins the locals of such a function (`VirSlotFlagPinned`); the library that
  C++ uses did not, and GCC's tests of it are C.
- **Fix and test**: `FunctionBuilder::finish` pins the slots of a function with `set_jump`; the test was seen to fail
  without it, and GCC's `pr60003.c` and `setjmp-3.c` now run through the library.
- **Class**: control that no edge shows.
- **Structure**: the builder that makes the instruction sets what it asks of the function.

### 2027-01-02 An overflow check of wide operands with a `bool` result stores "not zero"
- **Symptom**: `__builtin_add_overflow((__int128)2, 0, &b)` makes `b` true; the lowest bit of 2 is 0.
- **Reduced**: `vcc/overflow_to_bool.c`, `cxx/run/overflow-to-bool.cpp`.
- **Root cause**: the exact result was converted to `bool`, not cut to its width; the code for 64 bits had the case.
- **Why nothing caught it**: no test had a `bool` result with an operand over 64 bits or a `_BitInt`.
- **Fix and test**: `TwoWords::overflow` and the callers of `BigIntegers::exact` keep the lowest bit; both tests were seen
  to fail without it.
- **Class**: new: a conversion where the operation truncates.
- **Structure**: none known.

### 2027-01-02 A copy of a record with a vector at an odd offset is made with a store of the wrong width
- **Symptom**: `vir-equiv` on `vcc/vector_values.c`: "store: width 1 does not fit i32x4" behind `slot-forwarding`.
- **Root cause**: a copy whose bytes are known becomes their stores, and the width was the value's size, 16 bytes, whose logarithm
  does not fit in the flags' two bits: it became 1 byte and another alignment.  A vector's width is its lanes'.
- **Why nothing caught it**: the verifier runs between passes only with `-fvir-verify` and in `vir-equiv`, and no test copied a
  packed record with a vector that had just been stored.
- **Fix and test**: `copies_replace` asks the value's type; `vir/pass/slot-forwarding/change-copy-with-vector.vir`.

### 2027-01-02 An `_Atomic` vector is passed in general registers on arm64
- **Symptom**: a function that takes or returns an `_Atomic` vector of 8 or 16 bytes reads `x0` and `x1` where clang's caller
  wrote `q0`.
- **Root cause**: `PassingRules::atomic_vector` took the rule of `_Atomic` records, which clang has for no vector.
- **Why nothing caught it**: the convention had been compared with clang's on x86-64 alone.
- **Fix and test**: it is passed as the vector; one of another size, which LLVM splits, is an error.
  `asm-shape/a64-atomic-vector-argument.c`.
- **Class**: an ABI rule of clang's that the psABI does not state.

### 2027-01-02 A record with an array of no elements is passed in floating-point registers on arm64
- **Symptom**: `struct { float a; float tail[0]; }` by value in `s0`, where clang and GCC pass it in
  `w0`, in C and in C++; a call between objects of two compilers reads the wrong register.
- **Reduced**: `struct s { float a; float tail[0]; }; float f(struct s x) { return x.a; }`.
- **Root cause**: both front ends gave the classification a list of the record's scalars, in which
  an array of no elements is nothing.  AAPCS64's homogeneous aggregate, as both compilers read it,
  has no such member.
- **Why nothing caught it**: the `abi` suite's two halves are both compiled by vcc, and agree.
- **Fix and test**: `Field::no_elements` (`codegen/gen.h`), which ends the search for a homogeneous
  aggregate; `asm-shape/a64-array-of-no-elements-passing.cpp` and `-c.c`, both seen to fail without.
- **Class**: A.
- **Structure**: none known; the rule is in one place for the languages now.

### 2027-01-02 Windows x64: a vector wider than the registers is passed by one address
- **Symptom**: a function with a 32- or 64-byte vector, called from or calling clang's code, read its arguments
  from the wrong registers and its result from the wrong place; MinGW's `long double` and `__float128` results
  came back in xmm0 and not through a pointer.  C++ on Windows x64.
- **Reduced**: `typedef float W __attribute__((vector_size(32))); W f(W a, W b) { return a + b; }`
- **Root cause**: the rules said "an argument by the address of a copy, a wide result through a pointer".
  LLVM first splits the value into the registers that the function has: one address for each part, and the
  result in up to four registers.
- **Why nothing caught it**: both sides of every test were ours, and agreed.
- **Fix and test**: #2158, L9; `asm-shape/x64-windows-wide-vectors.c`, `-cxx.cpp`, `x64-mingw-run-time.c`; seen
  to fail without the fix.  Linked with clang's objects by hand, without AVX, with it and with AVX-512.
- **Class**: A.
- **Structure**: signatures of both front ends compared with clang's IR for every type a function can take.
