# Plan: one front end for C and C++

Decided by the owner 2026-12-30: there is one C and C++ front end,
`src/frontend/cplusplus`.  The old C front end's code moved into it, as
`frontend/cplusplus/c/`: C's one pass over the tokens.  From there each file is
adopted, adjusted, or replaced by a routine that C++ has too.

## Steps

| Step | What | Status |
|---|---|---|
| 1 | `frontend/c` moved to `frontend/cplusplus/c/`, with its headers | done |
| 2 | One entry point: `cplusplus::compile`, for both languages | done |
| 2b | C's files in the C++ side's style, before more is replaced (section "Style") | done |
| 3 | C's routines replaced by common ones (table "Left") | attributes, feature queries, warning groups, literals and complex constants done |
| 4 | One set of options and one way to report a diagnostic (section "Options and diagnostics") | done |
| 5 | What the code generator asks of the AST (`unit.h`, `ast-builder.h`, constant evaluation) apart from the parser, so that C's parser and analysis become part of the module `cplusplus` instead of `cc`, which is below the code generator (section "What the code generator asks of C") | designed |

## Style

Decided by the owner 2026-12-30: C's files get the C++ side's style before more
of their routines are replaced.  Each row changes no behaviour, and SQLite is
measured after it.

| What | At the move | Status |
|---|---|---|
| `cc::` inside `namespace cc` | 16,551 | done |
| unnamed, unscoped `enum`s to `enum class` or `constexpr` | 43 | done, and checked |
| `malloc`, `free` and the like to the containers of `common/` | 87 | done, and checked |
| `reinterpret_cast` | 57 | done: gone, or explained, and checked |
| C arrays to `std::array` | 139 | done, and checked |
| macros that a function or a constant can replace | 65 | done, and checked |
| `nullptr` (the C++ side has none) | 738 | done, and checked |
| pointer-and-count and null-terminated arguments of the diagnostics to lists | 90 calls | done |
| locals declared empty and set later | 470 | done |
| `goto` | 32 | done, and checked |

No source check leaves `c/` out any more, and the lint baselines have no row for
it: new code there is held to what the C++ side's is.

## Benchmark at each replacement

A C routine is replaced only with SQLite measured before and after, in C and in
C++ (`-fsyntax-only -w`): user-mode instructions, and milliseconds beside them
(the best of ten runs on one core), in the table "Done".  C stays at or below
358 M instructions and 33 ms; the instructions decide, as the time varies on a
shared machine.  A replacement that makes C
slower is changed until it does not, or is left out.

## Why C keeps its own pass

SQLite's amalgamation, `-fsyntax-only -w`, user-mode instructions:

| Front end | Instructions | Time |
|---|---|---|
| C (`-x c`) | 358 M | 32 ms |
| C++ (`-x c++`) | 1,479 M | 112 ms |

C makes typed 24-byte nodes in one pass over the tokens; C++ makes a syntax
tree, analyses it and lowers the result.  Doing the C++ front end's work in one
pass was estimated to save about 400 M instructions: closer, but not parity.

## What is shared, what is not

- **Hot, stays in C:** expressions, statements, declarators, declarations,
  conversions, types, the common cases of literals and constants.
- **Shared:** facts (tables of names, answers, signatures) and arithmetic that
  needs neither front end's types.  They go to `src/include/frontend/`, or to
  `common/` when nothing in them is a language's.
- **Not worth it:** rules that are mostly questions to one front end's type
  system.  An abstraction over both would cost more lines than it saves.

A merge is done when the old copies are gone, the answers are compared before
and after (a change is a fixed bug, with a test), and the benchmark holds.

## Done

| What | Net lines | SQLite, C (M) | C++ (M) |
|---|---|---|---|
| Complex constants (`common/complex-arithmetic.h`) | -184 | | |
| Attribute names, nine lists (`frontend/attribute-names.h`) | -4,709 | | |
| Feature queries, four tables (`frontend/pp/feature-answers.h`), and warning groups, two lists (`diag/diagnostic-groups.h`) | -6,050 | 358.2 to 358.0 (first three rows) | 1,479.1 to 1,478.6 |
| Literals: the parts of a number and the characters of a literal (`frontend/lex/literal.h`) | +185 | 358.0 to 358.1 | 1,478.6 to 1,479.6 |
| The move to `frontend/cplusplus/c/` and the one entry point | about 0 | 358.1 to 358.2 (32.6 ms, 32.6 ms) | 1,479.6 to 1,479.5 (113 ms, 114 ms) |
| Style: typed kinds (four `enum class` steps) | | 358.0 to 358.1 (32.6 ms, 31.9 ms) | 1,479.7 to 1,479.8 (111 ms, 111 ms) |
| Style: arrays, macros, `goto`, casts | +10 | 358.1 to 358.5 (32.0 ms, 32.0 ms) | 1,479.8 to 1,479.8 (111 ms, 110 ms) |
| Style: `replay.cpp`, the arrays of `Context` | +5 | 358.5 to 358.5 (32.1 ms, 32.1 ms) | 1,479.7 to 1,479.8 (110 ms, 110 ms) |
| Declaration replay removed (off unless `VCC_DR=1`), with its hooks and its coverage counters | -4,480 | 358.6 to 357.8 | 1,479.8 to 1,479.8 |
| Constant evaluation: the floating-point classes and comparisons (`common::float_class`, `frontend::fold_float_class`, `frontend::fold_float_compare`) | -4 | 357.7 to 357.8 | 1,479.8 to 1,479.8 |
| Constant evaluation: conversions between numbers (`common::float_round`, `common::float_of_integer`; C had two copies of the chain by type) | -71 | 357.8 to 357.7 | 1,479.8 to 1,479.8 |
| Constant evaluation: minimum and maximum (`frontend::fold_float_extremum`), and one evaluator in C for the string and memory functions, which C++ folded and C mostly refused | +78 | 357.9 to 357.7 (31.9 ms, 32.0 ms; 40.2 MB, 40.2 MB) | 1,479.7 to 1,479.8 (112 ms, 110 ms; 55.2 MB, 55.0 MB) |
| Builtin rules: the atomics (`frontend/atomic-builtins.h`: from a name, the operand types and memory orders it takes).  C has the checks it lacked and clang's messages for them, floating-point fetch operations, and `_Atomic` in the names of types | +209 | 357.6 to 357.7 (32.3 ms, 32.3 ms; 40.2 MB, 40.2 MB) | 1,479.8 to 1,479.8 (114 ms, 111 ms; 55 MB, 55 MB) |
| Builtin rules: the arguments (`frontend/builtin-arguments.h`: which of them shall be constants, and their values).  C converts a builtin's arguments as a call's and has clang's checks of floating-point and integer operands; C++ checks the constants template arguments give | +300 | 357.7 to 357.7 (36.6 ms, 36.7 ms; 40.2 MB, 40.2 MB) | 1,479.8 to 1,479.8 (127 ms, 128 ms; 57 MB, 53 MB) |
| Builtins C lacked: C23's functions of bits, `__builtin_bitreverseg`, `__builtin_bswapg`, `__builtin_align_up` and its like, `__builtin_launder`, `__builtin_clear_padding` (bodies in C: `c/builtin-body.cpp`, `c/builtins-pointer.cpp`); `__builtin_alloca_with_align` in both languages | +528 | 357.6 to 357.7 (33.4 ms, 33.2 ms; 40.2 MB, 40.2 MB) | 1,480.2 to 1,479.8 (114 ms, 113 ms; 54 MB, 54 MB) |
| Builtins C lacked: a `_Float16`'s and a `__float128`'s library functions, by a rule on the name (`c/builtins-float.cpp`; C++ has the `_Float16`'s too), the functions of lanes (`frontend/lane-builtins.h`, a row each: `__builtin_elementwise_pow`, `__builtin_reduce_maximum`) with clang's checks, and ten small ones (`__builtin_memcpy_inline`, `__builtin_vprintf`) | +1006 | 357.7 to 357.7 (33.2 ms, 33.7 ms; 40.2 MB, 40.2 MB) | 1,479.8 to 1,479.8 (116 ms, 115 ms; 54 MB, 53 MB) |
| Builtins C lacked: the loads and stores of a mask's lanes (`c/builtins-masked.cpp`), `__builtin_dump_struct` (`c/builtins-dump.cpp`), `__builtin_addressof`, `__builtin_function_start`, and the unwinder's and other small ones as bodies | +1198 | 357.7 to 357.7 (32.1 ms, 32.1 ms; 40.2 MB, 40.2 MB) | 1,479.8 to 1,479.8 (111 ms, 110 ms; 54 MB, 55 MB) |
| Builtins as bodies (`frontend/builtin-bodies.h`): one text for both languages.  C parses it at the call; C++ gets it as an always_inline function, and only a unit that names one does (`parser/builtin-definitions.cpp`).  C++ compiles the masked accesses, the unwinder's builtins and seven small ones it refused; C has `__builtin_vectorelements` | +640 | 357.8 to 357.9 (48.9 ms, 48.0 ms on a busy machine; 40.2 MB, 40.2 MB) | 1,479.8 to 1,479.8 (172 ms, 173 ms; 55 MB, 55 MB) |
| The functions of lanes from one table (`frontend/lane-builtins.h`): C++ gets a function of each type of a lane and one of a vector, instead of 31 operators of its own.  C++ has all of them, for `_Float16` and `__float128` lanes too, and `abs` and `fma` in constant expressions; C has `nearbyint` of a `_Float16` | +253 | 357.9 to 357.8 (37.1 ms, 37.1 ms; 40.2 MB, 40.2 MB) | 1,479.8 to 1,479.9 (131 ms, 131 ms; 55 MB, 55 MB) |
| C23's functions of bits as bodies in C++ too: 14 functions, instead of a signature, a constant evaluation and three lowerings (a word, two words, any `_BitInt`).  C's registry has a body's row from `builtin-bodies.h`, and the tables of the library's functions are generated from clang's (`c/library-builtins.h`, equal to the 720 rows kept by hand).  `__builtin_clzg(x, width)`, `std::countl_zero`'s, has no test of zero in C++ | −1337 | 357.8 to 357.8 (32.3 ms, 31.8 ms; 40.2 MB, 40.2 MB) | 1,479.9 to 1,480.0 (111 ms, 110 ms; 54 MB, 54 MB) |
| x86-64's SSE2 shuffles, shifts, conversions and comparisons: 19 more rows of `x86_instructions`, instead of an expression in each front end.  A shift by a count is one instruction; `x86-operators` folds the shuffle that keeps the order and the shift that leaves nothing | −403 | 357.8 to 357.9 (34.0 ms, 33.9 ms; 40.2 MB, 40.2 MB) | 1,479.9 to 1,479.9 (117 ms, 116 ms; 54 MB, 54 MB) |
| What was left of the builtins: C's library functions from the generated table, `__builtin_dump_struct`'s formats (`frontend/dump-formats.h`), add with carry, and C's rotations and counts of a `_BitInt` as bodies; functions and record flags nothing used | −1,000 | 357.9 to 357.8 (32.5 ms, 32.5 ms; 40.2 MB, 40.2 MB) | 1,479.9 to 1,479.9 (112 ms, 112 ms; 55 MB, 55 MB) |
| The checks of a `printf` format: one reader (`c/format-string.cpp`) and clang's rule for what a conversion expects as code (`c/format-conversion.cpp`), instead of a generated table of arm64's answers and its generator.  C checks on every target, C++ for the first time | see below | 418.8 to 418.9 (development build) | 1,739.1 to 1,741.2 (development build) |
| `-Wreturn-type`, `-Winvalid-noreturn` and the warnings of uninitialized variables: one control-flow graph and its two solvers (`frontend/flow.h`), a walk for each tree.  C had three passes with a walk each; C++ had none of the warnings | see below | 418.9 to 403.8 (development build; `-Wall` 454.2 to 436.7) | 1,741.0 to 1,744.6 (development build; `-Wall` 1,746.8 to 1,849) |
| "Did you mean": clang's search for the closest name (`frontend/spelling.h`), and the headers of the library's names (`c/libnames.h`, with the 169 functions it lacked).  C++ suggests for the first time, for a name alone or in a namespace, class or enumeration; C suggests nothing when two names are as close, as clang | +480 | 403.8 to 404.1 (development build) | 1,745.0 to 1,744.9 (development build) |
| Where the members of a record go (`frontend/record-placement.h`): bit-fields, `packed`, `aligned`, `#pragma pack` and `ms_struct`.  C++ adds its bases and empty subobjects, and so has `ms_struct`, `-mms-bitfields` and the bit-fields of MinGW, which it refused.  28,308 random records are clang's | +66 | 404.1 to 404.0 (development build) | 1,744.9 to 1,745.0 (development build) |
| Integers of any size (`common/big-integer.h`, which C++ had): C's constants of `_BitInt` beyond 128 bits, their conversions, literals and overflow.  Its messages have decimal numbers, as clang's.  12,000 random constants are clang's | -339 | 404.0 to 403.5 (development build) | 1,745.2 to 1,745.0 (development build) |
| `__has_builtin`: one table of clang's answers for each target (`frontend/pp/feature-answers.h`); C++'s own has only what C does not answer the same.  C++ now knows the C library's functions as builtins, and no longer claims arm64's on WebAssembly; GNU's functions are builtins in the GNU modes only, in C too | -235 | 403.5 to 403.4 (dev build) | 1,745.1 to 1,745.0 (dev build) |
| Warning options, pragmas and groups, and the error limit (`diag/warning-policy.h`), and one home for each language option: section "Options and diagnostics".  C has `__declspec` with `-fdeclspec`, and `-fno-dollars-in-identifiers` works in both | -177 | 403.5 to 403.6 (dev build; 40.3 MB, 40.3 MB) | 1,741.0 to 1,741.0 (dev build) |

The SSE2 step in instructions of a file with each of the 19 builtins: C++
877 to 648 at `-O0`, 454 to 185 at `-O1`, 479 to 210 at `-O2`; C 1,349 to 691,
368 to 188, 396 to 213.

C's counts of a `_BitInt`, 20 million at `-O2`, before and after: `popcountg`
of 1,000 bits 404 ms and 209 ms, `clzg` of 257 bits 39 and 29, of 1,000 bits 190
and 167, `ctzg` of 257 bits 22 and 22.  They are larger at `-O0` (`popcountg` of
1,000 bits 133 and 219 instructions), and that one is unrolled at `-O2` (111
and 309).

Of 101 literals, C answered 49 differently from clang before the literal step
and one after it: no error for `1.0lf`, `'\x'` or `'\777'`, and `0o17`,
`'\x{41}'` and `'\N{...}'` refused.  The plain integer and the plain bytes of a
string stay inline in C.

Of the 1,839 constant classifications and comparisons compared with clang on
x86-64 and arm64 none differed, before or after.  One case outside them did, in
C: an integer too large for the other operand's type is an infinity.

Of the folded conversions (2,170 rows of 16 bytes of values, both targets) C had
125 rows unlike clang's and now has none: a NaN's payload was lost.

Of 151 constants made with the library's string, memory and minimum functions, C
now folds each that clang does.

Memory is what the compiler allocates (`RssAnon` at exit).  The peak resident
size also counts the pages of the compiler's own file, and differs by 1 MB
between two copies of one binary.

Of 112,000 conversions and arguments (ten targets and languages) two are
unlike clang's: an unsigned enumeration with `%lc` or `%wc` in macOS's C++.

The flow warnings of C++ cost 0.1 % of the standard headers and 0.3 % of
Stockfish with `-Wall`.  SQLite's 5.9 % is its C: 925 of its 2,554 functions
declare a variable and give it a value later, in more than one place.  The rest
are not walked (`FindUnset`).  Of the 4,758 files of `test/cxx/run` nine
differ from clang, none in `-Wreturn-type`: clang's checks of references,
fields and constructors under the same names, and the order in two macros.

### Speed of the C++ analysis

After the sharing, the work that C++ did more than once.  Release build, one
core, `-fsyntax-only`, the best of several runs:

| File | Instructions (M) | Time (ms) | Clang 23 (ms) |
|---|---|---|---|
| OpenTTD `economy.cpp` | 5,689 to 5,128 | 465 to 436 | 1,667 |
| OpenTTD `network_gui.cpp` | 4,779 to 4,403 | 400 to 378 | 1,314 |
| OpenTTD `town_cmd.cpp` | 5,770 to 5,271 | 467 to 443 | 1,770 |
| abseil `parse.cc` | 4,312 to 3,917 | 351 to 331 | 1,073 |
| abseil `log_message.cc` | 2,830 to 2,580 | 233 to 217 | 723 |
| abseil `arg.cc` | 1,596 to 1,529 | 133 to 130 | 338 |
| abseil `str_cat.cc` | 1,488 to 1,428 | 124 to 121 | 313 |
| `<regex>` and other headers | 2,086 to 1,890 | 169 to 160 | 587 |
| Stockfish | 3,543 to 3,249 | 287 to 273 | 907 |
| SQLite as C++ | 1,485 to 1,482 | 111 to 110 | 250 |

Allocated memory, the median of nine runs: +0.2 to +2 %, at most 1.5 MB.
SQLite in C is unchanged (343 M, 30.6 ms).

What was done again, and is not now:

- a function template's deduction with the same arguments, the failed ones until
  something new is declared or defined (`sema/storage/deduced-functions.h`);
- which of two constraints is the more constrained, for each call;
- the search of all specializations of the unit at each template-id, in the
  parser (6,000 of them: 1,079 M to 395 M);
- a full comparison with each earlier partial specialization (1,500 of one
  template: 2,207 M to 426 M);
- the quotient of a decimal literal, a bit at a time.

Of 35 constructs generated 1,500 and 6,000 times, 27 take four times as long and
five grow with the square as in clang: overloads, operators, using-directives
and the uses of partial specializations.  Three do where clang's do not: partial
specializations of one template, the friends of one class and the labels of one
function.  What is left is flat: no function has more than 3 % of the
instructions, and the kernel's share (9 to 13 %) is memory used for the first
time.

## Options and diagnostics

How severe a warning is, is decided once (`diag/warning-policy.h`), from what the
diagnostic is by itself and clang's table of groups.  C named the groups of a
warning at each of 130 calls, and the lists were incomplete; its default errors
were four option bits set by exact names.  Four files of warnings
with 20 sets of options each differed from clang in 476 lines and now differ in
301: 248 are warnings that C does not have, and most of the others the flow
warnings that C gives after an error and clang does not.

Two things stay apart, each for a reason:

- The pragmas in effect at a place are found by location in C and in the
  preprocessor, and by token in C++, whose function bodies are analysed after
  the pragmas behind them were read.  What a pragma does is common.
- C's calls give a format and its arguments, C++'s the finished text of a
  `DiagnosticId` or of sema's.  Both end in `diag::record_emit`.

An option that both languages obey is in `cc::Options`, `pp::Opts` or
`diag::Options`; `cplusplus::FrontEndOptions` has what only C++ has.

## What the code generator asks of C

The design of step 5.  U1 is done.  Decided by the owner 2027-01-01: C's
lowering comes first ([PLAN-c-lowering.md](PLAN-c-lowering.md), #2158), which has U1 as its piece
L2; U2 to U4 come after it, or after its trial (L1) if that stops it.

Today the code generator is above the module `cc`, and `cc` is all of C: 40,500 lines
of parser and analysis.  So C cannot be in `cplusplus`, which is above the code
generator, and C++ and Rust open a C parser's context for each unit, to have
somewhere to put their types and symbols.  What the code generator takes is three
things, which have nothing to do with each other:

| What | Who makes it | Who reads it |
|---|---|---|
| The unit: types, records, symbols, attributes, data, assembly, options | C, C++, Rust | all of `codegen/` and `arch/` |
| The tree: `Node`, `AstNodeKind` | C | `data-objects.cpp`, `psabi-warnings.cpp`, 11 files in all |
| Answers about the tree: constant evaluation first | C | 46 calls of `eval`, five calls of four others |

**The unit becomes a module of its own, `unit`, below the code generator and every front
end.**  The tree stays C's.  The code generator gets its answers through a table of
functions that C fills in, as `translation_unit_run` is given the generator today.

```
lex, diag, pp  <  unit  <  codegen  <  cplusplus (with C), rust  <  driver
```

| Step | What | Shows that it is done |
|---|---|---|
| U1, done | C++ and Rust make no nodes.  `ast_builder_asm` gives the number of the assembly statement, which is all its callers read.  A processor's builtin is a record of its row in the table and its operands' sizes and constants (`X86BuiltinCall`), which `arch/x64/codegen/simd.cpp` reads in place of a node | no `ast_builder_node` outside C |
| U2 | `src/unit/`: the record types of `cc.h` and `ast.h`, `Unit`, the options, the making of types and symbols, record layout, `ast-builder`, `unit-records`, and the builtins' ids, names and library kinds.  A C type rule that reports an error stays in C.  C++ and Rust open a `Unit`, not a C context | `codegen` and `rust` compile without C's headers, but for the tree's |
| U3 | `UnitQueries`, a table in `Unit`: `eval`, `initializer_subobject_find`, `bit_cast_object_read`, `builtin_object_size`, `type_diagnostic_name`.  A unit without a tree has none | `codegen` calls no function of C's |
| U4 | `frontend/cplusplus/c/` joins the module `cplusplus`; `cc` is gone.  `vtest --check layering` gets the row `unit`, and `codegen` loses `c` | the check holds it |

Each is a pull request.  U1 and U3 do not need each other; U2 comes after U1, U4 last.

**The tree's readers.**  C's walker is gone (L10 of PLAN-c-lowering.md).  What is left in the code generator that reads
nodes: `data-objects.cpp`, `psabi-warnings.cpp`, and a few lines each in `link-unit`, `unit-facts`, `unwritten-statics`,
`symbol-name`, `debug-frame` and the targets' inline assembly.  They become C's or ask through `UnitQueries`; then `Node`
and `AstNodeKind` are in a header of C's alone.

**Not chosen:**

- *Constant evaluation into `unit`.*  It would take the builtins' rules, object
  representation and the diagnostics with it: most of C's analysis.
- *Functions that `codegen` declares and C defines.*  The layering check sees includes, not
  calls, so the edge would be there and hidden.

**Cost.**  `eval` becomes a call through a pointer, 46 places, none of them in the
parser.  The layout of `Ast` stays: the per-node tables first, under 504 bytes.  Names stay
in the namespace `cc` while files move, and are renamed in one change at the end.
Each step is measured with SQLite in C and C++ and with `-c` at `-O0` and `-O2`, and
U1 to U4 must give byte for byte the objects they gave before.

**Gain.**  One front end as a module, and C can then call the C++ side's routines
directly, without a home below both.  Few lines go by themselves; that is #2158.

## Left

Sizes are the lines of C / C++ on the subject, not what a merge saves.

| What | C / C++ | How |
|---|---|---|
| Constant evaluation | 4,742 / 13,369 | the arithmetic below the values, after `builtin-fold.h`: the floating-point operations and the library calls are done |
| Builtin rules | | done: see "Builtins, reviewed" |
| Initializers | 1,299 / 6,042 | probably not: mostly each front end's types |

### Builtins, reviewed

About 740 of the builtins that are not a processor's own are in both languages.
What each still has twice, the lines of C / C++:

| What | C / C++ | Verdict |
|---|---|---|
| Names, signatures and library functions | one generator, but C's registry has rows by hand | done for the library functions: a signature by hand only for the 16 that the generated table lacks |
| `__builtin_dump_struct` | the walk over the members | done: the formats are one table (`dump-formats.h`); the walk is each front end's |
| x86-64's vector builtins | the general instructions' texts | done: a byte blend as text costs two instructions more, a string compare's constant is in the instruction's text |
| C's counts of a `_BitInt` and its rotations | bodies / own | done for C.  C++ keeps its own: as functions its rotations were 4,001 instructions instead of 2,289 at `-O0`, and libc++ names `__builtin_clzg` in every unit |
| `__builtin_object_size` | 286 / in the analysis | no: it reads each front end's expressions |
| Atomics | 555 / 1,174 | the rules are one table (`atomic-builtins.h`); the rest is typing and code |
| Carries | bodies / own | no: arm64 has `adcs`, and C++ evaluates them |
| Classifications of floating-point values | nodes / own | no: the folding is one (`builtin-fold.h`), the code is VIR's in each |
| Alignments, `__builtin_clear_padding`, `__builtin_launder` | 355 / about 250 | no: pointers in constant expressions, and each one's record layout |
| Lanes with an instruction or a constant value | `direct` in `lane-builtins.h` | no: a call of a body is more code |

Refused in both: `__builtin_eh_return` and `__builtin_call_with_static_chain`
(need the code generator), `__builtin_load_half` and the `CFString`s (another
language or system).  Before C++11 the functions of bits are no constant
expressions, as a body there has no `constexpr`.
