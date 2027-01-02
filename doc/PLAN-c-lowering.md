# Plan: C's code through the library that C++ uses

Issue [#2158](https://github.com/jdahlin/vroom/issues/2158).  Decided by the owner 2026-12-08,
and on 2027-01-01 to come before the code generator is taken apart from C's parser (steps U2
to U4 of [PLAN-c-cxx-sharing.md](PLAN-c-cxx-sharing.md)).  **Status: approved 2027-01-01;
L0 to L10 are done, with the ports and the arm64 kernel of "Checks of each piece".**
The text below is the plan as it was; each piece's result is beside it.

Goal: one lowering library, `codegen/gen/`.  C, C++ and Rust each walk their own tree and call it.
C's walker (`codegen/walk/`) and what only it uses are gone.  Nothing gets slower: not
compiling, not memory, not the code.

Marks: **[run]** was tried or measured for this plan, **[read]** is from the source only.

## Pieces

All are commits of one pull request with base main (the owner, 2027-01-01), each piece its own, and the tree is
good if the work stops after any of them.
"Old" and "new" are lines of `src/`, estimates but for what the last section counts.

| # | What | Old, deleted | New | Good without the rest |
|---|---|---|---|---|
| L0 | C++ conditions with `++` or an assignment in them branch directly (section 3) | 0 | 20 | yes: faster C++ |
| L1 | **The trial**: the hook, and C's lowering of scalars, pointers, records, bit-fields, control flow, calls and variable arguments | 0 | 2,500-3,500 | lands only if it holds the limits |
| L2 | U1 of the other plan: C++ and Rust make no tree nodes; a processor's builtin is a record | 350 | 250 | yes |
| L3 | Questions answered after inlining, in VIR; the walker stops inlining | 900-1,300 | 600-900 | yes: fixes C++ |
| L4 | `long double`, `__float128`, `_Float16`: C++'s code moves to `gen/` (`WideValues`), C's lowering calls it | 0 | 600 | yes |
| L5 | The same for `__int128`, `_BitInt` and overflow checks | 1,050 | 250 | yes |
| L6 | The same for vectors, then x86-64's and WebAssembly's builtins | 2,200 | 400 | yes |
| L7 | The same for atomics | 450 | 100 | yes |
| L8 | The same for inline assembly | 1,750 | 250 | yes |
| L9 | C's lowering of what is left: VLAs, `cleanup`, statement expressions, computed `goto`, the types of L4 to L8, builtins, attributes of functions | 0 | 3,000-4,000 | yes, with two paths |
| L10 | The walker goes, with `opt/`, the prepass and the builder's part that only it uses | 17,000-19,000 | 300 | the end |

L0, L2 and L3 to L8 are worth having whatever the trial says.  All but L10 can change
places after L1, except that L8 and the builtins of L6 need L2, and L9 needs them all.
**In L4 to L8 it is C's lowering that calls what is shared, not the walker** (changed 2027-01-02, when the trial had
landed): a walker that calls it needs code that L10 throws away, and C's lowering needs the types anyway.  So the
"Old, deleted" of these rows goes with the walker, in L10; until then the walker's copies serve what is declined for another reason.

L0 takes away a known difference before the trial measures it.  **Done**: zlib as C++ runs 5,260 M instructions
at `-O2` (6,125 M before it, 5,102 M as C), its text is 79.8 KB (80.8 KB), and compiling costs the same.  zstd does not change.

## 1. Where it is

`src/frontend/cplusplus/c/lower/`, namespace `cc`, in the table of `vtest --check layering` a row
of its own, `c/lower`, above `codegen`, as `sema/lower` is.  It reads C's tree through a typed
view for each kind of node (`tree.h`, the one file that knows what `Node`'s `a`, `b` and `c` are), asks
C's `eval`, and calls `FunctionBuilder`.  The code generator never includes it: it gets a
function to call, as `translation_unit_run` gets the generator today.

What moves down into `codegen/gen/` takes a description in place of a front end's type:
`VectorShape`, `Extended`, `Passing` and `Place` are there already.  How tied C++'s code is to
sema, by lines that name an expression:

| Subject | C++ | C | Names an expression | Verdict |
|---|---|---|---|---|
| `_BitInt` over 128 bits | 1,308 | 500 | 33 of 1,135 | moves nearly whole |
| `__int128`, overflow | 1,316 | 585 | 110 | operations move, the walk over the expression stays |
| x87, binary128, half | 949 | 1,119 | 55 | moves |
| Vectors | 2,151 | 1,600 | 134 | lanes, shuffles and conversions move |
| x86-64's builtins | 983 | 1,165 | 61 | moves, after L2 |
| Atomics | 1,265 | 450 | 57 | moves; the alignment of an expression stays |
| Inline assembly | 1,193 | 2,074 | 191 | registers, constraints and descriptors move; reading and writing operands is a call back |
| Complex | 562 | in C's parser | 63 | stays in each: C makes two scalars of it |
| Calls: classes of arguments | 672 in `gen/` | 1,300 | | C uses `PassingRules` |

Rust has its own copies too (`lower-wide`, `lower-quads`, `lower-vectors`, `lower-atomics`,
`lower-assembly`: 1,988 lines).  They can follow, and are not in this plan's count.

## 2. One function at a time

**Yes.**  The walker is called in two places (`virbuild_function_save` and
`virbuild_function_try` in `codegen/vir/build-attempt.cpp`), each for one function.  C gives the unit a
hook; both places ask it first, and it answers "not mine" before it has made an instruction,
or makes the whole function.  That is better than making functions beforehand: `-O0` keeps its
threads and keeps no function in memory, and nothing that no code reaches is made.

At `-O1` and up C's functions are kept as VIR in `prebuilt_functions` **already**,
and loaded from there as C++'s are (`codegen_functions_save`).  Who made them is not visible
after that.  At `-O0` they are walked when they are emitted.

| Question | Answer | |
|---|---|---|
| Inlining between the two kinds, `-O1` and up | One pool, one inliner. SQLite: all 1,483 functions come from the pool | [run] |
| ... a walked function that inlines on the tree (L3) | The callee's tree is there as long as the walker is | [read] |
| ... `always_inline` at `-O0` | **A gap.** A new caller finds no VIR of a walked callee. Until L3 such a callee is kept at `-O0` too, or its caller is not taken | [read] |
| Statics, unused ones dropped | Found from the VIR's symbols | [run] |
| `-g` | Two ways to note the variables: the walker's records and `NamedBlocks::debug_events`, chosen for each function (`debug_function_load`, else `debug_prebuilt_locals`). Both are in use; not both in one unit | [read] |
| `-flto` | The object has VIR. x86-64's builtins kept a tree node in it until L2 | [run] |
| Tail calls, `setjmp`, VLAs, `asm`, computed `goto`, `cleanup`, `va_arg` | Right from the pool at `-O1`, `-O2`, `-O3 -fPIC`, `-O2 -g`, `-O2 -flto` | [run] |

[run] here means walked functions through the pool, where a new one will be.  A unit with both
kinds does not exist yet: the trial shows it, by compiling every other function of the C
suites the old way, by a developer option of the `-fvir-*` family that goes away with L10.

During the work a construct C's new lowering lacks goes to the walker.  After L10 it is an error.

## 3. What C++ shows

zstd 1.6.0 and zlib 1.4 compile as both languages.  As C they go the old way and as C++
(`-fno-exceptions` for size and speed) the new way, with the same passes behind.  So much of the trial's answer can
be had now [run], release build of `8929b89a8d`, x86-64, one core:

| | C, walker | C++, library | |
|---|---|---|---|
| zstd, code generation, `-O0` | 3,443 M instructions | 5,927 M | +72 % |
| ... `-O1` / `-O2` / `-O3` | 10,473 / 10,812 / 11,458 M | 9,703 / 9,901 / 10,425 M | **-7 / -8 / -9 %** |
| zlib, code generation, `-O0` | 244 M | 293 M | +20 % |
| ... `-O1` / `-O2` / `-O3` | 883 / 875 / 875 M | 966 / 999 / 1,017 M | +9 / +14 / +16 % |
| zstd, text, `-O0` / `-O2` | 1,195 / 694 KB | 1,876 / 707 KB | +57 / +1.8 % |
| zlib, text, `-O0` / `-O2` | 111.1 / 76.4 KB | 110.6 / 80.8 KB | -0.4 / +5.7 % |
| zstd, run at `-O2`, instructions / cycles | 7,739 / 1,685 M | 7,530 / 1,793 M | -2.7 / +6.4 % |
| zlib, run at `-O2`, instructions / cycles | 5,102 / 2,720 M | 6,125 / 2,817 M | +20 / +3.6 % |

"Code generation" is `-c` without `-fsyntax-only`; for C++ it includes sema's lowering.  The machine
was shared: cycles are the best of three, and differ by a few per cent between runs.

- **It is not free and not hopeless.**  Optimized compiling is cheaper on zstd and dearer
  on zlib.  As it stands the library would fail the limits below on zlib.
- **One cause is known (L0).**  zlib's `longest_match` has 46 % more instructions.  Its loops
  test `*++scan == *++match && ...` several times and then `scan < strend`.  Such a loop of four tests is 32
  instructions from C++ and 21 from C; with subscripts in place of `++` both are 21 [run].  C++ branches on each
  operand only where `makes_no_temporary` (`sema/lower/statements.cpp`) knows every expression in
  the condition, and it does not list `Assigned` and `PostIncrement` [read].  Else the inner `&&` becomes a value,
  tested again. It is most of zlib's 20 %: 3 % is left with L0.
- **zstd at `-O0`** is full of `always_inline` functions with constant arguments.  The walker folds their
  conditions as it copies; the library does not, and neither does clang, whose text is
  1,961 KB.  See "For the owner".

Why zstd's cycles go up with fewer instructions, and zlib's compile time, is not known yet.

## 4. The trial (L1)

Before, on this branch [run], `-w -c`, one core, best of ten:

| | `-O0` | `-O1` | `-O2` | `-O3` |
|---|---|---|---|---|
| SQLite 3.50.4, compile, M instructions | 3,648 | 19,907 | 20,091 | 22,136 |
| ... ms | 286 | 1,608 | 1,629 | 1,758 |
| ... peak resident, MB | 120 | 154 | 155 | 158 |
| ... text, bytes (clang 23) | 1,081,998 (1,027,088) | 1,180,060 (1,069,158) | 1,195,372 (1,101,190) | 1,281,747 (1,202,238) |
| speedtest1 `--size 25`, M instructions (clang) | 9,407 (9,417) | 5,282 (5,163) | 5,289 (5,031) | 5,274 (4,994) |
| ... M cycles (clang) | 3,255 (3,251) | 1,713 (1,693) | 1,698 (1,655) | 1,705 (1,657) |
| zlib `deflate.c`, compile, M instructions | 102 | 303 | 296 | 297 |
| zlib, run, M instructions (clang) | 10,207 (10,782) | 5,086 (4,599) | 5,102 (4,364) | 5,102 (4,361) |
| ... M cycles (clang) | 4,201 (4,221) | 2,726 (2,736) | 2,720 (2,677) | 2,731 (2,688) |

zlib's last two rows at `-O1` and `-O3`, and clang's, are of another day's binary, whose instructions at `-O0` and `-O2` are the same.

**What the walk costs by itself** is at least 8 % of SQLite's instructions at `-O0` and 2 % at `-O2`
(a profile by function name, so a lower bound [run]).  What decides is the shape of the VIR that the passes
then get: the walker makes values of locals as it goes, the library makes slots that `promote` takes.

The trial counts when the new lowering makes 95 % of SQLite's and all of zlib's functions,
without a wrong result in `vcc gcc tcc` at every level and with `-fvir-verify`.

| | Lands | Stops |
|---|---|---|
| Compile, instructions, SQLite | `-O0` +3 %, `-O1` and up +1 % | over +8 %, +3 % |
| Peak memory | +2 % | over +5 % |
| Text | `-O0` +2 %, `-O1` and up +0.5 % | over +5 %, +2 % |
| Run, instructions and cycles, SQLite and zlib | +1 %, and no further from clang at `-O2` | over +3 % |

"Stops" is after each cause has been named and a repair tried, not at the first
measurement.  Then L1 is closed unmerged, L0 and L2 to L8 go on by themselves, and U2 to U4 are done with the walker in place.
Between the columns the owner decides from the table.

**Result: it lands.**  The walker, then the library, the same build and day, `-fvir-c-functions=walker` and without [run]:

| | `-O0` | `-O1` | `-O2` | `-O3` |
|---|---|---|---|---|
| SQLite, compile, M instructions | 3,961 → 3,440 (-13 %) | 21,043 → 20,305 (-3.5 %) | 21,196 → 20,395 (-3.8 %) | 22,089 → 21,144 (-4.3 %) |
| ... peak resident, MB | 117 → 114 | 152 → 149 | 152 → 150 | 153 → 151 |
| ... text, bytes | 1,081,998 → 1,039,234 (-4.0 %) | 1,176,772 → 1,169,795 (-0.6 %) | 1,190,532 → 1,178,387 (-1.0 %) | 1,233,659 → 1,221,479 (-1.0 %) |
| speedtest1, M instructions | 9,407 → 8,908 (-5 %) | 5,279 → 5,265 (-0.3 %) | 5,288 → 5,275 (-0.2 %) | 5,298 → 5,286 (-0.2 %) |
| zlib, compile, M instructions | 468 → 435 | 1,155 → 1,112 | 1,146 → 1,109 | 1,146 → 1,110 |
| ... text, bytes | 111,098 → 107,597 | 75,749 → 75,899 (+0.2 %) | 76,517 → 76,989 (+0.6 %) | 76,517 → 76,989 |
| ... run, M instructions | 10,207 → 9,865 (-3 %) | 5,086 → 5,122 (+0.7 %) | 5,102 → 5,135 (+0.6 %) | 5,102 → 5,135 |

It makes 2,519 of SQLite's 2,548 functions (the others have atomics: L7) and all 112 of zlib's.
Most of `-O0` is what the library now folds as it builds (constants, `x + 0`, tests of tests), which C++ and Rust get too.
What the trial found in the passes, and repaired there for every language: the inliner's block
frequencies of a loop whose blocks were not together (SQLite at `-O3` was 1,281,747 bytes), `tail-recursion`
and `unroll-branches` on the forms C++ writes, `aggregate-copy`, which refused any fill or copy that
said how it was aligned, and the register allocator, which kept a constant out of the register of the
result made in its place.
`-g` came with L1, not L9: where only functions without it came from the library, `-g` changed the code.

## 5. What the walker does that the library does not

Sizes are lines of functions; where each goes:

| What | Where today | Lines | Goes to |
|---|---|---|---|
| Inlining on the tree: `always_inline`, and callees that ask about an argument | `walk_call_inline_t`, `walk_call_can_inline_t`, the sizes in `prepass.cpp`, the rounds of `unit-emit.cpp` | 900-1,300 | VIR (L3) |
| Folding while walking, and no code behind a constant condition | `walk_integer_value_evaluate_t`, `walk_condition_*`, `condition-fold.cpp`, `known-bits.cpp` | 1,000 | C's `eval` for what the source decides, as clang at `-O0`; the rest is `simplify` |
| Constants read from `const` objects, a local array's known elements | `walk_const_object_*`, `walk_array_element*` | 250 | dropped: `simplify` with `constant_data` |
| Choices on arithmetic: division by constants, multiplication, `x ^ -1`, limits | `opt/`, 12 small files | 750 | dropped where `simplify` has the rule, else a rule there; a shape test for each |
| Switch as table, bit set or search | `walk_switch_*`, `opt/switch.cpp`, `virbuild_switch_*` | 500 | dropped: `switch_on`, and the bit sets in `switch-tree` |
| Sibling calls: whose locals escape | `opt/sibling-values.cpp`, `tail-borrow.cpp`, `tail.cpp` | 1,257 | `tail-borrow`'s facts stay as what the inliner is told; the rest is dropped for `virbuild_tail_call_scan` |
| Frame slots used again between statements | `walk_slot_*` | 200 | `end_slot` and slot hints at `-O0`; `slot-colouring` above |
| Locals as values from the start | `variables.cpp`, `virbuild_local` | 300 | dropped: slots and `promote`; the trial measures it |
| VLAs and their sizes, jumps into their scope | `walk_vla_*` | 400 | C's lowering |
| `cleanup`, with exceptions | `exceptions.cpp`, `walk_cleanup*` | 450 | C's lowering, with `landing_pad` |
| Bit-fields: clang's units, `_BitInt` ones | `walk_bitfield_*` | 450 | `gen/`: `Place` has those to 8 bytes; the rule for units is sema's today |
| `memcpy`, `fabs` and the like as instructions | `walk_memory_call_inline_t` and two more | 175 | C's builtins; `math-calls` and `simplify` have the rest |
| Arguments and results | `virbuild_classify`, `virbuild_params`, `virbuild_call` | 1,800 | `PassingRules`; new there: a call without a prototype, a transparent union |
| `-Wpsabi` by a walk of its own | `psabi-warnings.cpp` | 365 | noted by the lowering, as C++'s is |
| C's builtins | `walk_builtin_emit_t` | 1,073 | C's lowering, about half: many are common with C++'s |
| Wide types, vectors, atomics, assembly | the table of section 1 | 7,500 | `gen/` (L4 to L8) |

**L3, in more detail.**  SPEC-vir.md's R17 says that only the front end answers `__builtin_constant_p`.  So
C has to inline on the tree, and C++ gets it wrong [run], at `-O2` in an `always_inline` function called
with a constant:

| | C | C++ | clang, both |
|---|---|---|---|
| `__builtin_constant_p(x)` | 1 | 0 | 1 |
| `asm("..." :: "i"(n))` | compiles | error | compiles |
| a call of an `error` function that is never reached | compiles | error | compiles |
| `__builtin_object_size(p, 0)` | 24 | -1 | 24 |

L3 gives VIR the two questions as instructions, an assembly operand that shall be a constant by the time it is
printed, and the report of an `error` function's call when code is made for it, as LLVM does it.
At `-O0` the answers become clang's (0, an error, an error, -1); today C's are as with
optimization.  The kernel depends on all four, so L3 boots Debian on arm64 before it lands.

**Done**: the instructions are `isconst` and `objsize`, the pass is `constant-questions`, and `late-errors` reports the
rest; each answer in the table is now clang's in both languages, `warning` is C++'s too.  The walker inlines on the tree
only static functions that pass 32-byte vectors, until L6.  The rounds in which `unit-emit.cpp` made code again are gone.
What it costs: at `-O0` a C file with an `always_inline` function keeps the VIR of all its functions before
it compiles the first (SQLite: 4.5 % more instructions, 9 MB).  With the walker gone (L10), only the `always_inline` ones
are kept: each other function is made, has its calls inlined and is compiled at once.
The arm64 kernel (7.4-rc2, a small configuration, 1,097 files) links and boots Debian 13.  It found what no suite had:
a function with an `asm goto` was not inlined, a bit count of a constant was no constant, a `switch` kept the case that
a branch had excluded, if-conversion put an instruction between a call's two results, and an arm64 prologue in
the wrong place (`doc/CODEGEN-miscompiles.md`).

**L4, done.**  `gen::WideValues` has the operators, conversions, calls and classes of every type that VIR has no scalar
of, `__int128` too, so the first half of L5 came with it.  C++'s objects are the same bytes but for three at `-O0`, where
`-x` and `+x` of an `__int128` read the words in another order.  In C a wide value is the address of an object, as a
record's is (`c/lower/wide.cpp`).  SQLite and zlib do not change; compiling SQLite costs 0.2 % more at `-O0`.
What a C program sees: a sum of products of `_Float16` or `__bf16` is rounded once, as clang does.  A call that
initializes a record makes its result in the variable, and `x != x` reads `x` once: both for complex products.

**L5, done.**  `gen/` has the `_BitInt`s of any width (`BigIntegers`), the builtins that are operations of their own
(`BuiltinCode`, `TwoWords`) and bit-fields in any bytes (`load_bits`, `WideValues::load_bit_field`), moved from C++'s
lowering: its objects were the same bytes after each move.  C's calls them from `c/lower/wide.cpp` and
`c/lower/builtins.cpp`, which has the other builtins that are code too, but for atomics, `__builtin_flt_rounds` of x86-64 and
the processors'.  SQLite and zlib do not change; compiling them costs 0.1 % more at `-O2` and 0.4 % at `-O0`.
The results of 15 widths and of every builtin over 42,800 lines are clang's.  Found on the way, in C++ as well: a
`bool` result of an overflow check of wide operands was "not zero", a local written after `__builtin_setjmp` lost its
value, and an invalid encoding of an x87 number was a finite one.

**L6, done.**  The code of vectors (`VectorCode`, `FloatLanes`, the target's `LaneOperations`) and of the processors'
builtins (`BuiltinCall`, `X86BuiltinCode`) is in the library, moved from C++'s lowering; a shuffle's table is now a
constant of the function.  C's calls it from `c/lower/vectors.cpp` and `c/lower/processor-builtins.cpp`, and reads volatile
records and writes volatile initializers with the same routines.  SQLite and zlib are the same bytes from `-O1` on; compiling
them costs 0.1 % more at `-O2` and 0.2 % at `-O0`.  Every operator on 32 vector types at four levels and three instruction
sets gives clang's bytes.  The walker's did not: it rounded each step of an expression of halves, and read the left operand
of a sum of vectors after a call in the right one.  The builder now also computes lanes without SSE2, whose 16-byte
operations it made all the same, and a broadcast of a loaded integer reads memory itself.  Left for L9: vectors of 65 to
128 `bool`s as arguments, WebAssembly's builtins in C, and the errors about processors' builtins that the walker still
reports.

**L7, done.**  Atomic objects (`AtomicCode`, `codegen/atomic-code.h`) are in the library, moved from C++'s lowering, which
keeps the builtins' names and the assignments of its own tree; C's are in `c/lower/atomics.cpp`.  C now gives a load and a
store the memory order that is asked for (every store was an exchange), makes `x += v` and `x++` of an integer or a pointer one
instruction where it was a loop, and has `_Atomic` vectors, which were an error.  The test compares each operator with the
same one of a type without `_Atomic`, as gcc does it: clang 23 computes some of them wrong.  On arm64 an `_Atomic` vector
is now passed as clang passes it.  SQLite's run and text are the same; only the functions that had atomics are new to
the library.  Objects of more than 8 bytes are still calls that the front end writes as a tree (`c/atomic-wide.cpp`), which the
walker needs (gone with it in L10, but for `x op= y` of a complex object: `c/atomic-complex.cpp`).

**L8, done.**  Inline assembly is `AssemblyCode` (`codegen/assembly-code.h`, `codegen/vir/assembly-code.cpp`): a front end
describes the operands, is told for each whether its value, its place or its object is asked for, and gives that.
Constraints, alternatives, registers, the slots of `asm goto` and the descriptors of the instruction are the library's.
It is what C++'s lowering and C's walker had between them, so C++ now has the x87 stack, `rdx:rax`, alternatives chosen
together, SVE operands, and memory for what has no register left, each an error before
(`cxx/run/asm-register-pairs-and-alternatives.cpp`).  An immediate that is no constant but whose bits are all known is found on VIR
(`vir/proven-value.cpp`), from `-O1` as in clang, in C++ too.  `__builtin_flt_rounds` of arm64 is C's as well.  SQLite and
zlib have no such statement: their code is the same, and compiling them costs the same.

**L9, done but for the ports.**  C's lowering makes every function of the C suites on Linux, and on macOS, Windows, MinGW
and WebAssembly all that the walker makes; what it declines there the walker refuses too, so those errors are what
L10 has to move.  The library learnt from it how Windows x64 passes vectors wider than the registers (by the addresses of
their parts, and back in several registers) and MinGW's `long double`, in C++ as well; checked by linking with clang's objects.
Compiling SQLite takes 0.15 % more instructions at `-O0` and 0.03 % more at `-O2` than after L8; its run and zlib's
are the same.  The ports of "Checks of each piece" and the arm64 kernel are still to be built, with L10.

**L10, done.**  What C's lowering has no code for is an error.  The walker went, with `opt/`, `flow/`, the prepass, the
builder's part of `codegen/vir/`, arm64's and x86-64's classes of C types, and `c/atomic-wide.cpp`: 33,500 lines less and
1,700 more, by the linker's count of what nothing calls.  SQLite and zlib are as large and run as before; compiling SQLite takes 2.0 % fewer
instructions at `-O0` (3,439 to 3,370 M) and 0.3 % fewer at `-O2`.  Found by the last tests: `__builtin_classify_type` of an
operand with an effect was the walker's alone (glibc's `<tgmath.h>`), and the library gave libatomic the strongest memory
order whatever was asked.
A register variable of arm64 named `r0` to `r30`, as the kernel's firmware calls have, is that register: the walker took any.
PostgreSQL, CPython, FFmpeg, QEMU and Ruby pass their own tests (QEMU and Ruby from changed copies of their ports:
#2402, #2268), and the arm64 kernel (1,097 files) boots Debian 13.  They found three errors that no suite had: a statement
expression that ends with an array had no code, a variable that is the stack pointer was read from memory at a symbol `sp`,
and the size of what `calloc` gave was another number (L3; `doc/CODEGEN-miscompiles.md`).

## 6. U1

**Done**: an x86-64 builtin is a `codegen::X86BuiltinCall`, what its code needs (the table's row and the constants in it)
is in the `asm` instruction, and `ast_builder_node` is gone.  Of 10,300 objects of the C and C++ tests and 106 of Rust's, 50
differ, in the numbers of labels alone.

It belongs early, as L2, but not before the trial, which does not need it.  C's new lowering would otherwise
make tree nodes for the code generator to read, for an assembly statement and a processor's builtin,
and `-flto` would still write a part of the tree.  Both outcomes of the trial want it.

## 7. The lines

"13,000 to 18,000 fewer" holds, with the lower half the more likely.  Counted [run] with a script that follows names from
function to function, leaving out the walker's entry; such a count can miss a name made by a
macro, so it is good to some 5 %:

| Goes | Lines |
|---|---|
| `walk/` | 11,424 |
| `vir/lower-*.cpp`, of 11,899 | 9,000 alone the walker's, and about 800 when WebAssembly asks `PassingRules` |
| `opt/`, of 2,343 | 2,100 |
| `prepass.cpp`, `psabi-warnings.cpp` | 1,700 |
| `condition-fold`, `known-bits`, `expression-*`, `musttail` | 970 |
| `vir/exceptions`, `variables`, `builtins-bit`, the tree's readers in `link-unit` and `simd.cpp` | 1,100 |
| **Together** | **about 27,000** (`DECISIONS.md`: 24,000 to 27,000) |

| Comes | Lines |
|---|---|
| C's lowering (`DECISIONS.md` guessed 8,000 to 11,000 with the library's part) | 6,000-8,000 |
| Descriptions in place of types, where C++'s code moves | 1,000-1,800 |
| VIR: L3, and rules that only `opt/` had | 1,000-2,000 |
| **Together** | **8,000-12,000** |

Net 15,000 to 19,000 by this, and I would count on 13,000 to 15,000: every estimate of new code above is a guess, and the last
constructs cost more than the first.  **Before L10 the tree is about as large as it is now**: L3 to L8 take about
7,500 lines away, and L1 and L9 add 5,500 to 7,500.  Stopping between L9 and L10 is the worst place to stop.

Not counted: `data-objects.cpp` (1,198 lines), which makes the data of C's variables from the tree.  It is no lowering
of code; it moves to C's side in U2 to U4, or becomes the `RawData` that C++ gives.

## Checks of each piece

- `vcc gcc tcc`, `cxx-run` when `gen/` changes, at `-O 0`, `1`, `2` and `3`; `vir vir-shape vir-equiv asm-shape`; `vtest --check all`.
  CI runs arm64, WebAssembly and Windows; L4, L6 and L8 are not ready without them.
- SQLite and zlib measured as in section 4, and zstd in both languages; the numbers go in the pull
  request and here.
- **L4 to L8 compare objects** before and after for the C suites, SQLite and zlib.  A difference is explained, or it is a bug.
- A code change has a test that fails without it.  A found miscompile has its entry in `CODEGEN-miscompiles.md`.
- The ports that are C, by `vtest --tests --preset packages`, at L1, L3, L9 and L10: PostgreSQL, CPython, FFmpeg, QEMU, Ruby.
  The arm64 kernel at L3, L9 and L10.

## Risks

1. **The passes get other VIR than they were tuned on.**  C's parity with clang on SQLite and zlib comes from work on the walker's
   shapes.  This is what the trial is for.
2. **`-O0`**, in size and compile time, where nothing cleans up after the lowering.
3. **The kernel**, which depends on what is folded and when (L3).
4. **Two paths for a long time**: a fix in C's lowering is made twice from L1 to L10.  So L9 should follow L8 without
   other large work between them.
5. **Debug information**: `opt-debug` and `dwarf` compare what the walker notes.

## For the owner

- **`-O0` and constant arguments.**  Code like zstd's would grow by half and take 70 % longer to compile at `-O0`, and be as large as
  clang's.  Proposed: when the inliner copies an `always_inline` function at `-O0`, it leaves out the blocks that
  a constant argument rules out, as the walker does.  That is work in L3; whether it is enough is not tried.
- **The answers at `-O0`** in L3 become clang's.  A program that compiles at `-O0` today only because vcc folds more would stop compiling, as it does
  with clang.
