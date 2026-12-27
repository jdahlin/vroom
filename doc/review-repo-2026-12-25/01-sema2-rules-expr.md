# sema2 rules: expression / overload / conversion / initialization / statement — review notes

All paths are relative to `src/frontend/cplusplus/sema2/rules/` unless they
start with `src/` or `doc/`.  Line numbers are of the worktree at 1a884b98a4.

## Coverage

Module size: 41,087 lines (expression/ 25,080, initialization/ 5,569,
overload/ 5,032, statement/ 3,826, conversion/ 1,580).

Read in full (about 13,300 lines):
- overload/: overload-resolution.h (325), overload-resolution.cpp (1143),
  best-choice.h, better-function.{h,cpp} (182), candidate-functions.{h,cpp},
  implicit-conversion-sequence.{h,cpp} (636), list-conversion-sequence.cpp
  (204), user-conversion.{h,cpp} (415)
- conversion/standard-conversions.h (197)
- initialization/: initialization.h (536), initialization.cpp (2271),
  constructor-call.cpp (1212)
- expression/: expressions.h (1279), function-call.cpp (2204), noexcept.cpp,
  library-identity.cpp (113), overloaded-operators.cpp (665)
- statement/statement.cpp (160)
- doc/STYLE-sema.md

Sampled:
- expression/expression.cpp (lines 1-700 of 1345), binary-operators.cpp
  (1-230 of 562), logical-operators.cpp (20-110), pointer-casts.cpp (225-590
  of 591)
- statement/iteration-statement.cpp (function list, 570-660 of 867)
- overload/built-in-candidates.cpp (50-75 only)
- doc/PLAN-sema2.md, doc/PLAN-sema2-migration.md (the sections on
  invariants, "One authority per semantic question", "Structure left from
  the review of #1504", Open questions, Switching)
- `rg` over all five directories for: thread_local/static state, includes
  outside sema2, `.inc`, `EntityIndex`, `?:`, `OwnedArray<`, lambdas,
  `stack_guard_low`, `Diagnostics::Trap`, `context.within.*`, hard-coded
  spellings.

Not read:
- conversion/standard-conversions.cpp (810), composite-types.cpp (306),
  arithmetic-conversions.cpp (222)
- initialization/aggregate-initialization.cpp (848), list-initialization.cpp
  (702)
- overload/built-in-candidates.cpp (533), enable-if.cpp (433),
  overloaded-address.cpp (410)
- statement/: all but statement.cpp and the part of iteration-statement.cpp
  above (labels.cpp 449, range-for.cpp 344, musttail.cpp 298,
  attributed-statement.cpp 273, selection-statement.cpp 218, ...)
- expression/: new-expression.cpp (1026), member-access.cpp (989),
  builtin-call.cpp (918), constant-expression.cpp (897), cast-expression.cpp
  (862), lambda-capture.cpp (774), type-relations.cpp (713), type-traits.cpp
  (648), vector-operators.cpp (592), builtin-signatures.cpp (586),
  source-location.cpp (572), class-traits.cpp (569), lambda-expression.cpp
  (556), assignment.cpp (539), destructor-call.cpp (536), closure-type.cpp
  (522), pointer-to-member.cpp (504), vector-builtins.cpp (483),
  conditional-operator.cpp (473) and the ~40 smaller files.

Nothing was built or run; every PERF statement is from reading.

## State of the module

The module follows its own style guide closely in the small: no
thread-local or mutable static state, no `.inc` include, no `EntityIndex`,
no `?:`, no include of the old `sema/` (only "ported from" comments), one
failure path (`ill_formed`/`not_yet`), binary and logical operator chains
analysed iteratively.  What is weak is the layer above single rules: the
plan's invariant "each conversion classified once and its result kept" does
not hold between overload resolution and initialization (a user-defined or
list conversion is resolved to rank a candidate, thrown away, and resolved
again to apply it; reference binding has two full deciders and a third
partial one in the casts), `ExpressionRules` and `InitializationRules` are
god classes with caller-set mode flags, selection in
`OverloadResolution::best_operator` is entangled with instantiation and
use-marking side effects, and the style guide's "temporary lists are
`ScratchFrame`, never `OwnedArray`" is broken 77 times because the scratch
stack's LIFO discipline forces copies.  Several of the larger items are
already written down in `doc/PLAN-sema2.md` (marked KNOWN below).

## DUPLICATION

### [high] [CONFIRMED] User-defined and list conversions are resolved to rank a candidate and resolved again to apply it
initialization/initialization.cpp:1757-1759 (`convert_argument`) ignores
`ConversionSequence::by` (the conversion function or constructor overload
resolution already chose, overload/implicit-conversion-sequence.h:32-76) and
calls `copy_initialize`, which reaches `user_converted`
(initialization/constructor-call.cpp:911-946) and that runs
`UserConversionRules::to_class` from scratch.  The same holds for a braced
list argument: `ConversionSequenceRules::list_object`
(overload/list-conversion-sequence.cpp:104-141) ranks by running
`list_initialize` under a `Diagnostics::Trap`, discards the result, and the
chosen function's parameter is list-initialized again.
Harm: violates invariant 2 of doc/PLAN-sema2.md ("each conversion classified
once and its result kept"); two code paths can disagree on which function
converts (ranking uses the ranking's flags, application uses the
initialization's `direct`/`reference_temporary` flags, mutated by hand at
constructor-call.cpp:920); double work on every class-typed argument (see
PERF).
Smallest fix: let `convert_argument` apply `sequence.by` + `sequence.second`
directly for `Form::UserDefined` (one function building the node from a
chosen conversion, shared with `user_converted`); for lists keep the trial's
`Expression` in the sequence when the trap did not spring.

### [medium] [CONFIRMED] Reference binding has two full deciders and a third partial one — KNOWN (first two): doc/PLAN-sema2.md "One authority per semantic question", row Conversions
overload/implicit-conversion-sequence.cpp:262-351
(`ConversionSequenceRules::reference`) and
initialization/initialization.cpp:1529-1645 (`bind_reference`) both compute
reference-related / derived-to-base / reference-compatible, the cv subset
test, and the same `scalar_imaginary_part` refusal.  Not in the plan: the
third, expression/pointer-casts.cpp:345-503 (`reference_cast`), repeats
related/base/derived, bit-field and temporary decisions itself and then
calls `bind_reference` for the rest; at :486-489 it runs the whole binding
twice (`direct_binds` under a Trap, then `direct_bound`), and
`reference_conversion` (:513-528) runs `UserConversionRules::to_reference`
only to have `bind_reference` resolve the same conversion again.
Harm: three places to change for one rule of [dcl.init.ref]; trial + redo.
Smallest fix: `direct_binds`/`direct_bound` become one call that returns
`Analysed<Optional<Expression>>` from a single trapped run; `bind_reference`
takes the already chosen conversion.

### [medium] [CONFIRMED] `copy_initialize` re-derives which standard conversion applies
initialization/initialization.cpp:637-761 walks the same type-shape
decision tree (class? reference? array? arithmetic? pointer? bool?) as
`ConversionSequenceRules::standard`
(overload/implicit-conversion-sequence.cpp:214-252) and `ConversionRules`
(conversion/standard-conversions.h); `ConversionKind::*` for the integral
and floating conversions is chosen in initialization.cpp (11 places),
cast-expression.cpp (7) and standard-conversions.cpp (16).
Harm: a conversion that ranks as viable can be refused (or built
differently) when applied.
Smallest fix: `copy_initialize` of a non-class type asks
`ConversionSequenceRules::standard` once and applies the returned
`StandardConversion`.  (cast-expression.cpp's seven sites are SUSPECTED
only: the file was not read.)

### [medium] [CONFIRMED] The post-selection call sequence is written four times — KNOWN: doc/PLAN-sema2.md "Structure left from the review of #1504", Calls
`Attempt` + best viable + access + parameter frame + `pass_arguments` +
consteval/immediate + `await_definition` in `resolved_call`
(expression/function-call.cpp:1583), `member_function_call` (:1646),
`constructor_call` (initialization/constructor-call.cpp:372) and
`UserConversionRules::converted` (overload/user-conversion.cpp:333);
`operator_call` (expression/overloaded-operators.cpp:547-607) is a fifth
variant.  Inside them the block `if (!value) { failures.add...; }` is
repeated five times in `pass_arguments` (function-call.cpp:1957-2040) and
three times in `constructor_call`.  `OverloadResolution::Attempt attempt(`
appears in 15 places.

### [low] [CONFIRMED] Three tables of the assignment operators, two cv-subset predicates
`assigns` (expression/overloaded-operators.cpp:148-167), `applied_operator`
(overload/built-in-candidates.cpp:56), a third switch at
overload/overload-resolution.cpp:327, and `is_assignment_operator` (used at
overloaded-operators.cpp:566).  `within(CvQualifiers, CvQualifiers)`
(overload/implicit-conversion-sequence.cpp:64) and `keeps`
(expression/pointer-casts.cpp:64) are the same subset test with the
arguments in opposite order; it is also open-coded
(initialization.cpp:1557), and `CvQualifiers`
(`src/frontend/cplusplus/sema2/model/type.h:44`) has no such member.  "const
and not volatile" is open-coded 17 times in the rules (initialization.cpp
6).
Smallest fix: `CvQualifiers::includes(other)` and `is_const_only()`; one
constexpr table of the compound assignments giving the applied operator.

### [low] [CONFIRMED] "the function, or the template's pattern function" idiom 48 times
`pattern()->as_function()` after an `as_template()` test: 48 occurrences in
the rules (function-call.cpp 7, overloaded-operators.cpp:61-64), no shared
helper.  Next to it four near-identical set predicates in
expression/function-call.cpp (`names_static_member` :492,
`names_non_static_member` :632, `names_functions` :644, `names_one_member`
:1022) beside `LookupResult::all_functions()` /
`has_non_static_member_function()`.
Smallest fix: `Declaration::function_or_pattern()` in the model.

### [low] [CONFIRMED] Diagnostic wording helpers written more than once
- Ordinal suffix ("1st", "2nd"): overload/overload-resolution.cpp:286-295,
  initialization/initialization.cpp:1065, statement/musttail.cpp:81,
  declaration/function-definition.cpp:449.  Fix: one `Ordinal` format
  argument.
- `operator_symbol` (overload-resolution.cpp:344) and `operator_text`
  (:517): same purpose, different co_await test.
- Missing-qualifier computation: `conversion_note`
  (overload-resolution.cpp:245-248), `object_not_bound` (:488-491),
  initialization.cpp:1493.
- `count_matches` (overload-resolution.cpp:121) and `count_note` (:169):
  two formulations of the argument-count wording.

### [low] [CONFIRMED] Dead repeated tests
overload/implicit-conversion-sequence.cpp:630-632 repeats the test of
:608-610 (the second is unreachable); initialization/initialization.cpp:454
`if (type.is_enumeration())` cannot be true after :449.  Fix: delete.

## ARCHITECTURE

Largest files:

| lines | file |
|---|---|
| 2271 | initialization/initialization.cpp |
| 2204 | expression/function-call.cpp |
| 1345 | expression/expression.cpp |
| 1279 | expression/expressions.h |
| 1212 | initialization/constructor-call.cpp |
| 1143 | overload/overload-resolution.cpp |
| 1026 | expression/new-expression.cpp |
| 989 | expression/member-access.cpp |
| 918 | expression/builtin-call.cpp |
| 897 | expression/constant-expression.cpp |
| 867 | statement/iteration-statement.cpp |
| 862 | expression/cast-expression.cpp |
| 848 | initialization/aggregate-initialization.cpp |
| 810 | conversion/standard-conversions.cpp |

Largest functions (lines, approximate, counted from the opening brace):

| lines | function | at |
|---|---|---|
| 225 | `builtin_call` | expression/builtin-call.cpp:511 |
| 202 | `answer` | expression/type-traits.cpp:130 |
| 177 | `warn_operations` | initialization/initialization.cpp:1988 |
| 171 | `OverloadResolution::choose` | overload/overload-resolution.cpp:971 |
| 169 | `member_lookup` | expression/member-access.cpp:308 |
| 158 | `reference_cast` | expression/pointer-casts.cpp:345 |
| 153 | `new_expression` | expression/new-expression.cpp:165 |
| 152 | `qualified_id` | expression/expression.cpp:784 |
| 149 | `LambdaRules::instantiated` | expression/closure-type.cpp:76 |
| 147 | `compare_standard` | overload/implicit-conversion-sequence.cpp:488 |
| 145 | `unconverted_operand` | expression/expression.cpp:59 |
| 142 | `aggregate_class` | initialization/aggregate-initialization.cpp:432 |
| 136 | `member_expression` | expression/member-access.cpp:586 |
| 134 | `StatementRules::statement` | statement/statement.cpp:25 |
| 134 | `member_function_call` | expression/function-call.cpp:1653 |
| 133 | `check_narrowing` | initialization/initialization.cpp:498 |
| 124 | `copy_initialize` | initialization/initialization.cpp:638 |
| 124 | `overloaded_operator` | expression/overloaded-operators.cpp:419 |
| 114 | `bind_reference` | initialization/initialization.cpp:1529 |

### [high] [CONFIRMED] `ExpressionRules` and `InitializationRules` are god classes
expression/expressions.h is one class of about 330 member functions with 13
friend classes (:330-343); every expression file is a part of it, so there
is no interface between, say, casts and calls except "everything".
`InitializationRules` (initialization/initialization.h, about 110 methods)
also owns what is not initialization: `is_constant`, `constant_value`,
`converted_constant`, `check_constexpr`, `check_constinit`,
`fold_static_member`, the full-expression warning walker
(`check_full_expression`, `warn_operations`, initialization.cpp:1988) and
`base_conversion`.
Harm: any change recompiles and can reach all of it; the friend list shows
that the other rule classes already need its private parts.
Smallest fix (no behaviour change): move the warning walker and the
constant helpers out of `InitializationRules` to `ConstantExpressionRules`
and a class of their own; split `ExpressionRules` along the files that
already exist (casts, calls, operators) with the shared operand helpers in
a small base.

### [high] [CONFIRMED] `InitializationRules` is steered by public mutable flags that callers set by hand
initialization/initialization.h:315-329: `tried`, `access_checked`,
`direct`, `reference_temporary`, `converting`, `narrowing_checked` are
public data members.  Callers set them after construction
(`initialization.direct = true` in expression/pointer-casts.cpp:527, :544
and in expression/logical-operators.cpp; `reference_temporary = false`
inside `user_converted`, initialization/constructor-call.cpp:920; 50
`Restore<...>` guards in the module).
Harm: which initialization is performed depends on flag state at a
distance; a forgotten `Restore` changes the meaning of the next call on the
same object; this is how ranking and application of one conversion can
differ (first DUPLICATION finding).
Smallest fix: the flags become fields of `InitializedEntity` (already a
designated-initializer aggregate passed to the constructor), const for the
object's life.

### [medium] [CONFIRMED] `best_operator` mixes selection with effects
overload/overload-resolution.cpp:741-829: besides choosing it defines
defaulted members, instantiates (`TemplateRules::use`), checks the
parameters' destructor access, marks `main` used and appends to
`context.named_early`.  `UserConversionRules::converted`
(overload/user-conversion.cpp:333) builds a one-candidate
`OverloadResolution` only to get those effects.
Harm: speculative resolutions (under a Trap: `list_object`,
`direct_binds`) instantiate and mark used; the effects cannot be had
without a resolution object.
Smallest fix: a free `function_chosen(context, at, f)` holding the effects,
called by the five call builders.

### [medium] [CONFIRMED] Speculation by "run it under a Trap, then run it again"
`Diagnostics::Trap` in list-conversion-sequence.cpp, pointer-casts.cpp:551,
function-call.cpp (2), initialization.cpp, type-relations.cpp,
member-access.cpp, cast-expression.cpp, enable-if.cpp: at least the first
two discard the built expression and rebuild it.  Also
initialization/constructor-call.cpp:246-249 and :516-518 detect "the callee
reported something" by comparing `context.errors()` before and after.
Harm: arena nodes and instantiations made by the trial stay (MEMORY); the
error-count comparison is a second, implicit failure channel beside
`Analysed`.
Smallest fix: trials return their expression; notes are attached where the
`Failed` is received.

### [medium] [CONFIRMED] `OwnedArray` in rules against doc/STYLE-sema.md ("never an `OwnedArray`")
77 uses in these directories (user-conversion.cpp 14, function-call.cpp 10,
overloaded-address.cpp 8, built-in-candidates.h 7, user-conversion.h 6,
constructor-call.cpp 5, iteration-statement.cpp:589).  Most exist because a
`ScratchFrame` cannot outlive frames opened after it: `explicit_arguments`
copies `made` (function-call.cpp:1348), `consider_found` copies `written`
(:1450), `named_call` copies `explicit_` (:1509; the same data copied
twice), `argument_dependent_template` (:1393),
`associates_current_instantiation` (:281).
Harm: heap allocation on the call path, which the style guide forbids; rule
and code disagree, so neither is enforced.
Smallest fix: a second scratch stack for returned lists, or amend the style
guide to say where `OwnedArray` is allowed.

### [low] [CONFIRMED] Fixed limit of 64 function templates with explicit arguments
expression/expressions.h:941 `ExplicitEnds = std::array<uint32_t, 64>` with
sentinel bit `invalid_arguments = 1u << 31` (:944); the 65th template of one
name called with explicit template arguments is refused ("explicit
arguments of this many templates", expression/function-call.cpp:1341);
expression/expression.cpp:674 indexes `ends[i]` relying on that guard.
Harm: a hard limit clang does not have; 256 bytes copied by value inside
`Optional<ExplicitArguments>` parameters.
Smallest fix: a `ScratchFrame<uint32_t>` of ends.

### [low] [CONFIRMED] Ambient mode read ad hoc — KNOWN: doc/PLAN-sema2.md Open questions; TODO.md "Review of 2026-12-24"
`context.within.unevaluated` is read 53 times in these directories, and
compared with a sibling flag to mean a third thing
(`within.unevaluated == within.requirement_unevaluated`,
overload/overload-resolution.cpp:777, expression/function-call.cpp:1962).

### [low] [CONFIRMED] Contents that do not match the file or the directory
statement/iteration-statement.cpp holds the switch statement
(`switch_condition` :419, `distinct_values` :575, `case_constant` :703) and
`labeled_statement` (:757) although selection-statement.cpp and labels.cpp
exist.  The four directories expression/, overload/, initialization/ and
conversion/ include each other both ways (overload calls
`InitializationRules::one_argument_constructors` and `list_initialize`;
initialization calls overload; expression calls both and is called by
both): they are one component, not four layers.

### [low] [CONFIRMED] Library and vendor names (no project-specific case found)
What is hard-coded is clang's own special-casing, each marked `[impl.clang]`
or `[ext:]`: `std::move`/`forward`/`addressof`/... through
`context.library_names()` (expression/library-identity.cpp),
`reference_wrapper` by spelling (:36), `__int128_t`/`__uint128_t`
(function-call.cpp:85-86), the `__builtin_matrix_` prefix (:939),
libstdc++'s `std::source_location::__impl` members `_M_file_name`,
`_M_line`, ... (expression/source-location.cpp:367-372, :459-463; clang
knows the same names).  Nothing for one project (no Skia/V8/Stockfish
names).

### [low] [CONFIRMED] Dependence on the C front end's headers
expression/builtin-call.cpp:22-23 and vector-builtins.cpp:15 include
`frontend/c/cpu-supports.h` and `frontend/sema2-x86-builtins.h` (behind the
first is `src/include/frontend/c/cpu-supports.inc`): the only dependence of
these directories on the C front end, and an `.inc` at one remove.

## OWNERSHIP

### [medium] [SUSPECTED] `context.parameter_copies` pushed and truncated by hand
initialization/initialization.cpp:814-823 (`class_copy`) appends to
`context.parameter_copies` and truncates it on the way out without a guard
object, while `Restore<T>` is used for everything else.
Harm: an early `return ...failure()` added between the two leaves the stack
one deeper, and later copies read a stale entry.
Settle: check every return between :814 and :823; smallest fix is an RAII
frame for the list.

### [low] [CONFIRMED] Frames held by reference across calls that append — by design, no stale span found
`OverloadResolution` keeps `const ScratchFrame<Expression> &arguments` and
a `written_arguments` pointer; `ExplicitArguments::given` is a frame
reference with the comment "not its span: the scratch may move".
`overloaded_operator` builds four operand frames before the resolution
"whose candidates grow" (expression/overloaded-operators.cpp:435-448,
:477).  In what I read, spans into the scratch are copied to an
`OwnedArray` before deduction can append.  The discipline is carried by
comments only; a span of a frame used after another frame grew would not be
caught by anything (the scratch is not among the ASan-poisoned arenas
AGENTS.md lists).
Smallest fix: in checked builds, a generation counter checked by the span.

### [low] [CONFIRMED] RAII is otherwise consistent
`ConstraintFailuresSince` (overload/overload-resolution.h:16-51),
`Restore<bool>` on `ranking.user_defined`, `EnteredScope`,
`Diagnostics::Trap`: paired by construction; no manual undo seen apart from
the item above and constructor-call.cpp:920.

## PERF

### [high] [CONFIRMED double work; SUSPECTED exponential] Ranking a braced list to a class runs the whole initialization, per candidate, per nesting level
overload/list-conversion-sequence.cpp:104-141: for each candidate whose
parameter is a class and whose argument is a braced list, `list_object`
runs `list_initialize` under a Trap (builds nodes, runs nested overload
resolution over the class's constructors, each of which ranks its own
braced-list arguments the same way).  The chosen candidate then initializes
again through `copy_initialize`.  The comment at
overload/overload-resolution.cpp:891-896 acknowledges the repetition.
n: with depth d of nested braces and c candidates per level taking a class,
the innermost list is initialized on the order of (2c)^d times.
Typical input: `std::map<K, std::vector<std::pair<A, B>>> m = {{k, {{a, b},
...}}, ...}`; nlohmann/json initializer lists.
Settle the exponent: count `list_initialize` entries on a three-level
initializer.
Smallest fix: keep the trial's result in the `ConversionSequence` (first
DUPLICATION finding), which removes the factor 2 per level; then a memo per
(list node, target type) in the resolution.

### [medium] [CONFIRMED] Conversion functions of a class are recollected, with heap arrays and an arena node each, per candidate
overload/user-conversion.cpp:137-216 (`UserConversionRules::functions`):
for every candidate × class-typed argument it recomputes `visible(c)` (a
walk of the base hierarchy with heap `OwnedArray`/`IndexSet`/`IndexMap`, no
per-class cache) and for each conversion function allocates a `MemberCall`
node through `result()` (:126-132) only to read a type and value category.
`has_conversions` (expression/overloaded-operators.cpp:305-313) runs the
same `visible` just to test emptiness, up to four times for one operator
expression (:320 and :511, each for both operands) and again in
`reference_cast` (pointer-casts.cpp:384), before `BuiltInCandidates`
collects them once more.
n: candidates × (bases of the argument's class + its conversion functions).
Typical input: `os << s` with a `std::string` against some dozens of
`operator<<` candidates.
Smallest fix: the list of visible conversion functions stored with the
class when it is completed (the class properties record); the yielded type
computed from the function's return type without a node.

### [medium] [CONFIRMED] Explicit template arguments analysed once per function template of the name
expression/function-call.cpp:1326-1376 (`explicit_arguments`) analyses the
written template-argument list again for each of the T function templates
found (T ≤ 64, see ARCHITECTURE), and the result is copied three times
(`its` → `made` → `given`).  Violates invariant 1 ("each expression
analysed once per context").
n: T templates × A written arguments (`std::get<0>(t)`, `make_unique<T>`).
Smallest fix: analyse the written arguments once into a form that does not
depend on the parameter kind, and match that per template.

### [medium] [CONFIRMED] Every operator with a class or enumeration operand does two lookups and two ADLs before any candidate is rejected
expression/overloaded-operators.cpp:419-502: `operator_lookup` for the
operator, a second for the rewritten name (`==` for `!=`, `<=>` for the
relational ones), one `ArgumentDependentLookup` each, results copied into
frames, then members looked up forwards and backwards.  `operator_lookup`
(:238-274) repeats the unqualified lookup once per enclosing class while
the result still holds member functions.  `matched_by_not_equal` (:86-94)
runs, per reversed `operator==` candidate that deduced, a scope lookup of
`operator!=` and a `corresponds` (template-parameter equivalence) against
each result; its loop does not stop at the first match.
n: for `a == b` with std types: (operator== candidates that deduce) ×
(operator!= declarations of that scope).
Smallest fix: break on the first match; start `operator_lookup` from the
innermost non-class scope instead of looping; the answer of
`matched_by_not_equal` kept per declaration.

### [low] [CONFIRMED] ADL constructed two or three times for one call
expression/function-call.cpp:703 and :727, then `named_call` :1498;
`undeclared_call` :930 then `named_call`.  n: associated namespaces of the
arguments.  Fix: pass the constructed lookup down.

### [low] [SUSPECTED] Unqualified lookup of the callee twice per call
`postfix_operation` (function-call.cpp:66, :102) and then `unqualified_call`
(:956) / `template_name_call` (:869) when the parser did not record
`SyntaxFact::Call`.  Settle: read which paths reach :956 with the result of
:66 still at hand.

### [low] [CONFIRMED] Work in template bodies that overload resolution repeats
`waits_for_instantiation` (function-call.cpp:384-414) runs on every call;
in a template body `none_takes`/`may_take` (:313-364) compute implicit
conversion sequences per candidate that the resolution computes again.

### [low] [CONFIRMED] `noexcept` operand walked K+1 times
expression/noexcept.cpp:39-51 (`known_effects`) re-walks the whole operand
after each exception specification it instantiates, and
`noexcept_expression` walks once more (:113).  n: operand size × functions
with an uninstantiated specification.

### Notes (no finding)
`best_choice` (overload/best-choice.h) is a linear tournament (2n
comparisons), not n²; `viable_by_count` is called two to three times per
candidate; ambiguity notes are O(n).  The N³ ADL issue is recorded as fixed
in doc/PLAN-sema2.md "Overload sets".

### Recursion and frames
Expression analysis recurses per operand through `unconverted_operand`
(expression/expression.cpp:59, 145 lines, a `visit(Overloaded{...})` of 48
lambdas: one large frame per level), guarded by `port::stack_guard_low()`
at :67; `warn_operations` (initialization.cpp:1988) is guarded at :1990.
Binary and logical chains are loops (binary-operators.cpp:133-147,
logical-operators.cpp:84-97).

### [medium] [SUSPECTED] Statement analysis recurses without a stack guard
`StatementRules::statement` (statement/statement.cpp:25) has no guard and
nothing in statement/ calls `stack_guard_low`: a generated
`if ... else if ...` chain or deeply nested blocks recurse statement →
selection_statement → statement, with a 134-line visitor frame each.
Settle: check whether the parser bounds statement nesting before analysis;
otherwise add the guard at :25 as in expression.cpp:67.

## MEMORY

### [medium] [CONFIRMED] Speculative trials leave their nodes in the arena
A `MemberCall` per conversion-function candidate
(overload/user-conversion.cpp:131), a `BracedListNode` for the empty list
per ranking (overload/list-conversion-sequence.cpp:78), whole trial
initializations in `list_object` and `direct_binds`
(expression/pointer-casts.cpp:551): none is freed, and the count follows
the PERF findings above (candidates × conversions; (2c)^d for nested
lists).  The fix follows from keeping the trial's result and from not
building a node to read a type.

### [low] [SUSPECTED] `ConversionSequence` is wide and there is one per candidate × argument
overload/implicit-conversion-sequence.h:32-76: `Form`, a
`StandardConversion`, about nine `bool`s, `Optional<Function>`,
`Optional<uint32_t>`, a `Type`.  It lives in scratch, so the cost is cache
footprint during resolution, not peak memory.  Settle: `sizeof`; the bools
fit one byte of flags.

### [low] [CONFIRMED] 256-byte `ExplicitEnds` by value
expression/expressions.h:941, copied inside `Optional<ExplicitArguments>`
through `named_call` and `consider_found` (see ARCHITECTURE).

## BUGS

Met while reading, not hunted; none confirmed by running anything.

### [low] [SUSPECTED] `viable_by_count` keeps only the last parameter's pack flag
overload/overload-resolution.cpp:38-41: the loop assigns
`pack = static_cast<bool>(...)` for each parameter, so the value after the
loop is the last parameter's.  Probably the intent ("the last is a pack"),
but a pack that is not last is then counted as one required parameter.
Settle: what the callers expect for `f(Ts..., int)` with explicit `Ts`.

### [low] [SUSPECTED] `choose` takes the none-viable path when a failure was already diagnosed
overload/overload-resolution.cpp:992: `failures.any_on_diagnosed()` returns
before the viable set is looked at.  If a hard error inside one candidate
must fail the whole call this is right and only the reported reason is
off; settle by reading what sets `on_diagnosed`.

### [low] [SUSPECTED] `class_relation` computed twice in `reference_cast`
expression/pointer-casts.cpp:385 and :458 compute it for the same pair when
the operand's class has conversion functions (the first with `given`, the
second after `operand` may have become a `Materialize`, :371).  Harmless if
`class_relation` is pure; it can complete classes, so it is at least
repeated work.
