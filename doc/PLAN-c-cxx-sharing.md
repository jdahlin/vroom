# Plan: one C front end's speed, one copy of the rest

Decided 2026-12-30: the C front end (`src/frontend/c`) stays as the fast path
for C, and what is not sensitive to speed exists once, shared with the C++
front end.

## Why C keeps its own core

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
and after (a change is a fixed bug, with a test), and SQLite's instructions in
both languages have not gone up.

## Done

| What | Net lines |
|---|---|
| Complex constants (`common/complex-arithmetic.h`) | -184 |
| Attribute names, nine lists (`frontend/attribute-names.h`) | -4,709 |
| Feature queries, four tables (`frontend/pp/feature-answers.h`), and warning groups, two lists (`frontend/diagnostic-groups.h`) | -6,050 |
| Literals: the parts of a number and the characters of a literal (`frontend/lex/literal.h`) | +185, with the 48 wrong or missing diagnostics and forms of C below |

Of 101 literals, C answered 49 differently from clang before the literal step
and one after it: no error for `1.0lf`, `'\x'` or `'\777'`, and `0o17`,
`'\x{41}'` and `'\N{...}'` refused.  The plain integer and the plain bytes of a
string stay inline in C.

## Left

Sizes are the lines of C / C++ on the subject, not what a merge saves.

| What | C / C++ | How |
|---|---|---|
| C++'s own `__has_builtin` rows | 0 / 773 | into `feature-answers.h`, where the answer does not depend on the mode |
| Constant evaluation | 4,742 / 13,369 | the arithmetic below the values, after `builtin-fold.h`: conversions, floating-point folds |
| Builtin rules | 9,597 / 10,176 | names and signatures already have one generator; memory orders and operand classes as columns of it |
| Record layout | 474 / 1,704 | C's structs and bit-fields are the C++ layout without bases; measure first |
| Initializers | 1,299 / 6,042 | probably not: mostly each front end's types |

Open, for the owner: `frontend/c/replay.cpp` (4,120 lines, declaration replay)
is off unless `VCC_DR=1`, and `RESEARCH-header-sharing.md` says "decision open".
