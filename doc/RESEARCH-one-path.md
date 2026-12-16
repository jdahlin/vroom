# One path per language question: where else

2026-12-16, at `7a5e7d858` (the special-members pilot, PR 1402, net -4,027 lines).
Question: where else in the C++ front end do several paths answer one question of the
language, or does code predict what a general operation would say instead of calling it?
A to D are implemented since, on the same pull request: see "Outcome". The rest of this
document is the investigation as it was written, with its estimates.

## Outcome

Lines in `src/` without the tests, per step.

| Step | Net lines | Estimated | What is left |
|---|---:|---|---|
| Special members (the pilot) | -4,437 | | |
| A, built-in operator candidates | -1,063 | -900 to -1,150 | |
| B, user-defined conversions | -1,582 | -700 to -1,300 | |
| C, one form of a dependent expression | -1,675 | -1,200 to -2,500 | |
| D, constant addresses | -202 | -1,000 to -2,000 | the evaluator's own places (`evaluate_object`) |
| Emitters from before VIR, unused | -2,664 | not listed | |
| Corrections after the rebase | +63 | | |

E is not started.

User instructions against main, `-fsyntax-only`: OpenTTD's files -0.3 to -4.9 %,
nlohmann's json tests -6 %, all of libstdc++'s headers in one file -0.3 %; alone,
`<string>` +2.5 %, `<ranges>` +2.0 %, `<algorithm>` +1.3 % (the types written in
dependent expressions are collected as the template is read, not when it is mangled).

Known gap: a class or closure as a template argument (`template <auto F>` given a lambda)
whose copy main refused as not implemented is now reported as having no viable function.

**Answer:** yes, in five places; none is shown to be as large as the pilot. The best
next pilot is **A, built-in operator candidates**: the best counted, the most contained,
and half of what B needs.

## Ranking

| | Question | Lines in question | Net lines | Basis of the net | Disagreements with clang | Risk |
|---|---|---|---|---|---|---|
| A | Which operator candidate wins, built-in ones included | ~1,400-1,500 | -900 to -1,150 | old side counted, 350-500 new guessed | 110 of 3,290 programs | low-medium |
| B | Which user-defined conversion is chosen | ~1,700-2,000 | -700 to -1,300 | guess from reading | 287 of 4,752 programs | medium-high |
| C | Are two dependent expressions the same; how is one mangled | ~4,700 | -1,200 to -2,500 | old side counted, 2,000-3,000 new guessed | 2 confirmed forms | medium-high |
| D | What does a constant pointer or reference designate | ~2,100, and parts of more | -1,000 to -2,000 | old side counted, new code guessed | 170 of 534 inputs not handled | high |
| E | Which declaration does this redeclare, and is the merge valid | not separable yet | -500 to -1,200 | guess | 39 of 306 pairs | medium |

"Lines in question" was counted from function and block boundaries. Every figure for
*new* code is a guess, so every net is an estimate. Do not add the nets up: A and B
share code, and nobody has tried any of them.

## How it was checked

- Reading: every function of 100 lines or more in `sema/`, and the places that cite the
  same `[label]`. C, D and E were read by two subagents; I checked a sample of their
  claims, marked "confirmed by me".
- Generated programs: small feature sets multiplied out, accept/reject (`-fsyntax-only`,
  C++20) compared with clang++ 23. This misses a wrong function chosen when both accept.
- Run-time coverage, the helpers functions call, and the texts of errors and refusals:
  see "Which tools find these".

## A. Built-in operator candidates

- **Question.** [over.match.oper]/3.3 and [over.built]: built-in operators compete as
  candidates with the user's. Also [over.call.object]/2 (surrogate calls) and
  [expr.cond]/6.
- **Today.** The built-in candidates are never formed. `overloaded_operator`
  (`sema/overload/operator-candidates.cpp`, 1,852 lines) collects the user's candidates
  and predicts whether a built-in one would win:

| Part | Lines |
|---|---|
| helpers before it (`builtin_comparison_beats_all`, `viable_surrogate_target`, `converts_to_callable`, `preferred_pointer_conversion`, ...) | ~405 |
| filters on what a class converts to, surrogates, trials | ~280 |
| `builtin_via_conversion`, a lambda | 488 |
| the `beats_builtin` ladder | 184 |
| `arithmetic_conversion_of`, half of `conditional_class_operands` (`binary-expression.cpp` and `?:`) | ~80 |

- **One path.** Form the candidates of [over.built] from the operand types and the types
  the conversion functions yield; add surrogates the same way; call
  `best_viable_function` once; convert the operands by the winner's sequences. A
  candidate without a function is already tolerated there (`OverloadCandidate.type`).
- **Stays special.** The test that skips all of this when no operand is a class with
  conversion functions or an enumeration; [over.match.oper]/4 (no user conversion of an
  assignment's left operand); rewritten candidates; narrowing for `<=>`; extension
  vector types.
- **Correctness (confirmed).** 110 of 3,290 programs (14 sets of conversion functions,
  13 operators and sides, `[]`, `?:`, unary) differ:
  - 102 refused although clang accepts; 100 say "not implemented". 63 are a class with
    both `operator int*()` and `operator int()`, 25 a conversion function template.
  - 8 accepted although clang rejects, all narrowing in `<=>`, such as
    `s <=> i` where `s` converts to an unscoped enumeration.
  - In a real program: 3 of OpenTTD's 520 units are refused by this code ("a built-in
    operator on a class with conversion function templates", `autoreplace_gui.cpp:186`).
- **Cost.** Forming candidates is work, but only behind the filter. Not measured; the
  filter must stay cheap, since every overloaded operator asks it.
- **First step.** A generator for the binary arithmetic and pointer candidates only,
  called where `builtin_via_conversion` is called today, with the matrix above as a
  `vtest` suite (clang's verdicts checked in). It proves the idea if those 488 lines go
  and the matrix does not get worse. Stop if the generator needs a case per operator
  *and* class shape, or passes about 600 lines.

## B. The user-defined conversion that is chosen

- **Question.** [over.match.copy], [over.match.conv], [over.match.ref] and
  [over.best.ics], asked by [dcl.init]/17 and [dcl.init.ref]/5.
- **Today.** Chosen by hand-written loops, one per context, and chosen again when the
  conversion is performed, because the sequence does not carry the function. None calls
  `best_viable_function`; a tie or a second template becomes "unknown", then a refusal.
  - `overload/implicit-conversion-sequence.cpp`: `class_sequence` 238,
    `reference_sequence` 305 (~190 of them this), `conversion_function_to_class` 96, the
    tail of `implicit_conversion_sequence` ~60.
  - `class/conversion-function.cpp`: `conversion_function_call` 173,
    `conversion_function_for` 100, and about 105 in `conversion_may_yield_*` and
    similar.
  - `declaration/initializer.cpp`: `class_initialization` 386, `reference_binding`'s
    class part ~100, `converted_temporary_binding` 95, `class_reference_binding` 58 (these
    three report the same three errors), `no_class_conversion` 75.
  - `class/constructor.cpp`: ~150 of `construct`, `class_direct_initialization` and
    helpers.
  - By context: `switch_class_condition` 120, `delete`'s operand ~60,
    `conditional_conversion` 101.
- **One path.** As clang: one function collects converting constructors and conversion
  functions as `OverloadCandidate`s and calls `best_viable_function` (with
  [over.match.best]/2.2); the sequence carries the function; one "perform this sequence"
  step uses it.
- **Stays special.** Pre-C++17 temporaries, `_Atomic` and vector types, a generic
  lambda's conversion, what `explicit` allows per context, [over.best.ics]/4.
- **Correctness (confirmed).** 287 of 4,752 programs (8 constructor sets, 11 conversion
  sets, 3 value categories, 18 contexts) differ: 206 refused although clang accepts, 81
  accepted although clang rejects. vcc also disagrees with itself:

```c++
struct S; struct T { T(); T(S); }; struct S { operator T(); };
T t = s;          // ambiguous: vcc and clang reject
const T& r = s;   // clang: ambiguous; vcc accepts, also T&& and f(const T&)
```

- **Risk and cost.** Every class argument of every call goes through this, so compile
  time is the real danger; the specialization cache and the exact-constructor shortcut
  have to survive. Measure instructions on OpenTTD.
- **First step.** After A: replace `conversion_function_for`'s choice by candidates,
  keep its callers, run the matrix and count instructions.

## C. One representation of a dependent expression

- **Question.** [temp.over.link]/5-7 (equivalence) and the ABI's `<expression>`.
- **Today.** Three partial answers to "is it the same expression", and four mangler
  walkers: written casts, bindings, calls and types in `decltype-specifier.cpp` (932);
  `dependent_value_structure` and helpers in `template-argument.cpp` (~685);
  `expression_structure` and helpers (~210), which is hash-consed and refers to
  parameters by position; comparisons of tokens (~350); and the mangler's
  `expressions-*.cpp` (1,564 + 1,007 + 192 + 125).
- **One path.** Extend `expression_structure` to every form; equality becomes pointer
  equality; one mangler walks it.
- **Stays special.** What the ABI spells as written rather than resolved.
- **Correctness (confirmed by me).** Renaming `T` to `U` in a redeclaration with
  `decltype(T(1)+t)` makes vcc call it ambiguous; `template<class T> using A=T*;
  template<class U> using A=U*;` is refused.
- **Risk.** Mangling is byte-exact, so a mistake is a link error; `vtest suite
  cxx-mangle` and clang's symbols catch those.
- **First step.** Move `same_constraints` to `expression_structure`, extended for
  concept-ids and calls, then the constraint mangler. Stop if it again needs a collector
  per expression form.

## D. The constant evaluator's places

- **Question.** What a constant pointer designates: [expr.const], [expr.eq]/3,
  [conv.ptr]/3, [basic.start.static]/2.
- **Today.** Several representations of a place, with conversions between them: turning
  a value back into a tree 723 lines, handling per representation 652, and code
  emission's second address evaluator 729. clang has one (a root and a path).
- **Lines.** 2,104 counted whose job goes, 500-900 more from functions that shrink,
  900-1,500 new (both guesses); net -1,000 to -2,000.
- **Correctness.** 170 of 534 generated inputs are not handled, none with a wrong value
  (subagent). Confirmed by me: `constexpr const void *p = &ext.d[1];` refused; a
  downcast from a second base in an array refused; and a `constinit` object that points
  into its own array passes the analysis and is refused by code generation.
- **Risk.** High: the two largest functions of the front end (1,961 and 1,401 lines)
  depend on it. **First step.** Store each element's parent, then write relocations from
  the value; that alone tests the 729 lines.

## E. Find the previous declaration, then merge

- **Question.** [basic.link], [over.load], [dcl.fct.def.delete]/4, [except.spec]/4.
- **Today.** Each kind of declaration merges for itself: `declare`,
  `declare_in_block_with_linkage` 318, `friend_function` 435,
  `function_template_definition`, `friend_function_template` 184, `member_redeclaration`
  140, `define_member_template_of` 258, and others.
- **Correctness.** The main reason to do it. 18 kinds of declaration by 17 changes: vcc
  accepts 39 of 306 pairs that clang rejects. 14 are one check (`[[noreturn]]`) missing
  everywhere; 25 are checks that some paths have and others lack. Confirmed by me, all
  accepted: `= delete` on a redeclared template (the non-template is rejected),
  `noexcept` added to one, `static` on an out-of-class member template definition, a
  friend defined in two classes.
- **First step.** One merge function for the checks, called by `declare` and by the
  template paths.

## Smaller

- **A temporary's destructor** ([class.dtor]/15): checked separately in about 12 places.
  14 of 33 contexts with a private destructor are wrong (confirmed): `throw B();` and
  `new B[3]` are accepted, `B f(B *b) { return *b; }` is refused. A bug fix, few lines.
- **Explicit instantiation** ([temp.explicit]): five functions by kind of entity, about
  840 lines, with 41 refusals of their own, several the same in other words. 11 of 250
  programs differ. Perhaps -200 to -300 (guess).
- **An ambiguous name** ([namespace.udir]/6): the same error in 7 functions, 198 of 1,595
  programs differ, 160 of them accepted: `using N::m;` where `N` finds two `m`. Lookup
  should say "ambiguous" once. Correctness, few lines.
- **Access** ([class.access]): the error is reported from 17 places, yet only 14 of 720
  programs differ (`struct C::m y;` and `offsetof` miss the check). The check is shared.
- **Uninstantiated templates** ([temp.res]/8): 14 of 14 erroneous definitions accepted,
  such as `undeclared_thing();`. Adds code: not for this list.
- **Constructibility traits**: -150 to -280; 37 of 15,308 questions wrong.
- **Two inliners** (`inline_call` in `vir-build/`, `vir/inline.cpp`): -150 to -300, guess.
- **Trial analysis by hand** (~57 places that mark and undo): -100 to -300 at best.

## Which tools find these

Two were suggested during the work: run-time coverage, and comparing error messages and
"not implemented" calls. Each was also tried on the tree from before the pilot: would it
have pointed at what the pilot removed?

| Method | Would it have found the pilot? | What it gave here |
|---|---|---|
| Generated programs against clang | not tried | disagreements for A, B, D, E: the best evidence |
| Helpers that functions call in common | weakly: first hit at rank 66 | pairs from B, C and E in the first 45 |
| Similar error and refusal texts | weakly: one hit in 300, at rank 74 | B and E again, and two new leads |
| Coverage | no | how special-cased a *known* candidate is |

**Messages.** The analysis has 3,189 calls that report an error or a refusal, with 2,745
different texts; 121 texts come from more than one function. Pairs of functions with
similar texts rank `declare` / `declare_in_block_with_linkage` (E) first and
`class_reference_binding` / `reference_binding` (B) eighth; that is how the third copy in
B turned up. Refusals by label point at A: all 15 for [over.built] are in one function.
The limit: only 3 of the 59 functions the pilot removed reported anything. Code that
predicts an answer returns a bool, so this finds repeated *checks*, not simulations.

**Coverage.** Our own tests (3,696 files), OpenTTD (520 units) and clang's (4,236 files).
Of the lines the pilot removed, 26.6 % ran ten times or fewer, against 24.2 % of all
analysis code; within `sema/class` they were used *more* than what was kept (17.1 %
against 24.9 % rarely run). Two well-used functions that answer one question look healthy.
For a candidate already known it says how much exists for odd cases:

| Code | Run ten times or fewer |
|---|---|
| A: helpers / `beats_builtin` / `builtin_via_conversion` | 49 / 46 / 34 % |
| B: `no_class_conversion` / `reference_binding`, class part / `class_initialization` | 54 / 38 / 33 % |
| Ordinary standard conversions / `best_viable_function` | 21 / 10 % |

It also lists dead code: about 19,500 lines of the front end never ran, part of it the
paused Windows target, developer dumps, and code generation that `-fsyntax-only` skips.

A script on IR or assembly probably found nothing because the duplicates do not look
alike: they share a question, not instructions.

## Found on the way: a regression in the pilot

With libc++, this is accepted by clang and by the tree before the pilot (`a7b3de53b`), and
refused at `7a5e7d858` ("cannot be converted to a common type ([expr.cond])"). It fails 6
units of OpenTTD. It belongs to B's question.

```c++
#include <variant>
struct St { int v; }; struct En { int v; };
using R = std::variant<std::monostate, St, En>;
void g(R);
void f(St s, bool b) { g(b ? R{} : s); }   // v++ -std=c++20 -stdlib=libc++
```

## Not worth it

- Candidate collection for calls, constructors, operators: already shared.
- Instantiation: runs the ordinary analysis again, not a second one.
- Deduction variants: share `deduce_type` and `deduce_argument`.
- Partial ordering of functions and of classes: the rules differ.
- Class template definition, specialization, declaration: 100-200 lines at most.
- `evaluate_node` and `evaluate_object`: similar, but values against places (D).
- Evaluator and `vir-build/`: different outputs.
- `vir-build/`'s `initialize`, `value`, `address_of`: one per form of result.
- Constant arithmetic: already in `folding.cpp`.
- A generated child visitor: `children()` exists; 100-200 lines.
- Triviality, GNU builtins, destruction order: one definition each.
- Emission through C's AST: real, and already `PLAN-cxx-emit.md`.

Not examined closely: the preprocessor, vtable layout, calling conventions, closure
capture, walks over base classes.

## Recommendation

Pilot **A**, starting with the binary arithmetic and pointer candidates, and decide
after that step. If it holds, do **B** next: it uses the same candidates and fixes the
most wrong answers, but sits on the hot path. C may remove more lines, with much less
certainty.
