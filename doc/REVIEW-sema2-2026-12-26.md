# sema2: duplication, simplicity, performance, memory, ownership

Reviewed main `d471b866ae` (after #1720).  Paths start at
`src/frontend/cplusplus/sema2/`.  The review reads source: nothing was built
or run, so every behavioural consequence below is marked *inferred* and needs
a test before it is called a bug.  Three reading passes (rules, rules again
on what the first left, lowering with context and storage) and my own
measurements; each finding listed was read at the cited lines, the top ones
twice.  What was not read is at the end: this is the widest review so far,
but not every line.

Earlier reviews: `REVIEW-sema2-lowering.md` and `REVIEW-sema2-simplicity.md`
(2026-12-23).  Their correctness findings are fixed; what they left open is
in "Carried over".

## Summary

The layers hold.  `storage/` and `model/` include nothing above them,
`lower/` includes no `rules/` header, and there is next to no pasted code.
What there is instead is the same *rule* written a second time by a second
consumer, and facts that are derived again at each use because nothing
recorded them.  Those two are the review's subject.

| Area | Score | Main evidence |
|---|---|---|
| Layering | 9/10 | Include directions clean; one `storage/` include in `lower/`. |
| Textual duplication | 9/10 | 0.4% of lines in a repeated 8-line block, 2.1% in a 5-line one. |
| Rule duplication | 5/10 | Calls built in seven places, conversions and reference binding ruled twice, substitution restating analysis. |
| Semantic ownership | 6/10 | Linkage decided three times in lowering, key function by two rules, facts in `Context` side lists. |
| Simplicity | 5/10 | ~60 per-function fields in `Lowering`, ~150 in `Context`, results returned through object fields, 12-parameter calls. |
| Performance | 6/10 | Structors lowered twice, virtual table layouts rebuilt per use, linear memo tables, an uncached recursive dependence query. |
| Memory | 7/10 | Hot records tight and asserted; unit-sized tables for sparse data, a duplicated parameter list per function. |

## Size

`cloc --skip-uniqueness --include-ext=cpp,h`:

| Snapshot | Files | Code | Comment | Physical |
|---|---:|---:|---:|---:|
| #1540, 1f0c76b966 (12-23) | 349 | 126,396 | | 156,261 |
| fb41d9314f (12-23) | 360 | 126,915 | 23,598 | 157,013 |
| d471b866ae (12-26) | 443 | 163,637 | 29,284 | 201,460 |

Code grew 29% in three days over 381 commits.  By directory (physical lines):
rules 112,219 (261 files), lower 37,218 (68), context 31,771 (67), storage
8,544 (14), model 7,060 (26), syntax 4,387 (4).

Repeated blocks, counted over comment-free normalized lines (a window that
occurs twice anywhere in sema2):

| Window | Lines in a repeated block | rules | lower | context |
|---|---:|---:|---:|---:|
| 8 lines | 601 of 137,213 (0.4%) | 0.5% | 0.4% | 0.3% |
| 5 lines | 2,932 (2.1%) | 2.4% | 2.2% | 1.6% |

So a clone detector will not find the duplication below; reading does.

## A. One rule, written twice

Each of these is a place where a fix to the rule must be made in two files,
and where the two already differ.

### A1. A call is assembled in seven places, with differing steps (P2, effect inferred)

`rules/expression/function-call.cpp:1730-1757` (`resolved_call`),
`:1821-1921` (`member_function_call`, three exits),
`rules/expression/overloaded-operators.cpp:578-644`,
`rules/expression/assignment.cpp:389-409`,
`rules/overload/user-conversion.cpp:370-384`,
`rules/expression/builtin-call.cpp:779-800`,
`rules/initialization/constructor-call.cpp:538-547`.

Each copies the parameter types, calls `pass_arguments`, `to_member_class`,
`EnableIfRules::diagnose`, builds the node, then `call_made` and
`await_definition` or `immediate`.  Not all do every step:

- `ConstantExpressionRules::await_definition` (the constexpr specialization
  that may turn out immediate, `constant-expression.cpp:720`) is called at
  `function-call.cpp:1754`, `:1918` and `constructor-call.cpp:542` only.  An
  overloaded operator's call (`overloaded-operators.cpp:638-643`), an
  assignment, a conversion function and two of `member_function_call`'s exits
  never await.
- `call_made` (decltype's call tracking) is missing at
  `function-call.cpp:1843`, `assignment.cpp:405`, `user-conversion.cpp:381`.

**Change.** One `finish_call(place, chosen, object, converted)` that owns the
tail.  About -120 lines.  Test first: a constexpr operator template whose
body calls a consteval function, used before its definition.

### A2. `constructor_call` is a second `pass_arguments` (P2, effect inferred)

`rules/initialization/constructor-call.cpp:473-525` restates
`rules/expression/function-call.cpp:2090-2183`: default arguments, sequence
or copy-initialization, the ellipsis tail, the failure accumulation.  The
constructor's copy has no `default_argument_used` (`:2119-2121`) and no
completion of a parameter's class (`:2095-2109`).  The "add the failure, stop
if trapping or diagnosed, go on" block is written six times in one and three
in the other.  `pass_arguments` also takes the parameter types as a scratch
array that six callers fill by copying `f.parameters()`.

**Change.** One function over a `Function` (or a type list for an indirect
call); `Failures::stops(context, part)` for the block.  About -90 lines.
This supersedes item 5 of the simplicity review.

### A3. Scalar conversion is dispatched twice (P2)

Ranking and argument passing go through
`rules/conversion/standard-conversions.cpp:675-756` (`sequence`) and `apply`
(`:622-667`).  A variable, a return and a member go through the tail of
`copy_initialize` (`rules/initialization/initialization.cpp:708-760`), which
dispatches by hand to `pointer_conversion` (`:1405-1470`),
`member_pointer_conversion` (`:1485-1517`) and `converted_value`
(`:937-979`), restating the null pointer constant, array and function decay,
block pointer to `void *`, the writable string and integer to `nullptr_t`.
`T x = e;` and `f(e)` run different code for the same conversion.

**Change.** `copy_initialize`'s scalar tail becomes `sequence()` then
`apply()`, with one shared post-step (base check, changed-value warning).
About -110 lines.

### A4. Reference binding is written twice and resolved up to three times (P2)

`rules/overload/implicit-conversion-sequence.cpp:282-377` (`reference`) and
`rules/initialization/initialization.cpp:1568-1691` (`bind_reference`)
compute related, to-base and compatible the same way (ICS `:299-311` is
initialization `:1589-1602`), down to the same two refusals.
`convert_argument` (`:1803-1820`) then drops the ranked sequence and derives
the binding again; `temporary_bound` (`:1717-1754`) resolves a user
conversion only to look at the chosen function before `copy_initialize`
resolves it once more.

**Change.** One `ReferenceBinding` classification owned by initialization and
read by ranking; the conversion performed from the sequence's chosen
function.  About -80 lines and two overload resolutions per converted
reference argument.

### A5. Substitution restates analysis (P2, divergences inferred)

Substitution mostly delegates to the rules, which is the right design.  Where
it does not:

- **Unqualified calls.** `rules/template/dependent-substitution.cpp:531-687`
  is a second `unqualified_call` (`rules/expression/function-call.cpp:967-1073`):
  lookup, builtin fallback, reserved names, the ADL probe, the implied
  object, the retry when none is viable.  They differ: substitution refuses a
  dependent call through an object where analysis has `call_through`.
  `still_dependent` (`:207-262`) does the callee's lookup and discards it, and
  the `Call` case looks it up again (`:541-546`); the written arguments are
  substituted again at `:620`, `:630`, `:738`.
- **Member functions and the class's closing.** `rules/class/members.cpp:1187-1295`
  against `rules/template/instantiation.cpp:2925-3055` (the instantiation's
  declared-twice check has no `overloads_by_object`, [over.load]/2), and
  `rules/class/class-specifier.cpp:675-717` against
  `instantiation.cpp:2571-2599`: the same closing steps kept in step by hand.
- **Type formation.** Array element, function return and parameter rules are
  in `rules/declaration/declarator.cpp:608-647`, `:944-1000`, `:1176-1337`,
  again in `rules/template/type-substitution.cpp:123-125`, `:244-246`,
  `:281-294`, `:931-933`, and a third wording at `instantiation.cpp:2947-2953`.
  Substitution's array list has no "array of unknown bound".
- **Local declarations.** `rules/template/statement-substitution.cpp:992-1012`
  and `:170-200` restate `rules/declaration/variables.cpp:49-61`, `:646-667`
  and `placeholder-deduction.cpp:72-116`.

**Change.** `unqualified_call(name, found, arguments)` shared by both;
`MemberRules::declared_member` and `ClassRules::closed(Class)` called from
both; fault predicates per formed type that the declarator reports and
substitution maps to `invalid()`.  About -270 lines together.

### A6. Smaller ones (P3)

- "a type invalid with the template's arguments" written out 17 times beside
  `Substitution::invalid_arguments` (-70 lines).
- `Scope::encloses` exists (`model/scope.h:90`) and is hand-written at
  `expression/member-access.cpp:447`, `class/class-specifier.cpp:532`,
  `:1242`, `expression/expression.cpp:467`, `:898`, `class/local-class.cpp:39`.
- About 50 `...pattern()->as_function()` chains: one model accessor.
- `operator_symbol` and `operator_text`, the missing-cv computation, and the
  ambiguity message, each twice in `overload/overload-resolution.cpp`.
- The symbol prologue (asm label, exemption, parameter object) in both
  manglers (`lower/mangling.cpp:54-74`, `:200-221`;
  `lower/microsoft-mangling.cpp:65-100`).
- Twelve functions switch over `ExpressionKind`; four list all 65 kinds
  (`context/exception-specification.cpp:248`, `context/equivalence.cpp:213`,
  `context/evaluation/expression.cpp:564`,
  `rules/initialization/initialization.cpp:2075`).  Exhaustive switches are
  the house rule and `Expression::operands()` exists; the pure walkers
  (`operand_effects`, `warn_operations`) could state their few special kinds
  and fold `operands()` for the rest.  Worth doing only if it removes lines.

## B. Facts derived again instead of recorded

### B1. Linkage is decided three times in lowering (P2)

`lower/linkage.cpp:21-198` walks types and template arguments on each ask,
with a fresh `LocalNames` every time.  The Itanium mangler sets
`names_unit_local` as a side effect of writing a name (`lower/mangling.cpp:420`,
`:1934`, `:1950`, `:2055`, with eight `Restore` points), and the Microsoft
mangler does the same on its own (`lower/microsoft-mangling.cpp:650-753`).
`Lowering::unit_local` ORs the answers (`lower/lowering.cpp:2520-2523`), and
`found_table_home` encodes a class's whole name only to read the flag
(`lower/virtual-tables.cpp:61-64`).

**Change.** [basic.link] is analysis's: one answer per declaration
(`DeclarationRecord` has `internal` and `without_linkage` already); the
manglers stop tracking it.  About -250 lines.

### B2. The key function has two owners with two rules (P2; P1 on arm64 Darwin if confirmed)

`Class::key_function(later_counts)` (`storage/model.cpp:3554-3568`) walks the
members at each call.  Analysis asks with the default
(`context/function.cpp:226`), lowering with Darwin's rule
(`lower/virtual-tables.cpp:43`).  For a virtual function declared in the
class and defined `inline` later the two name different functions, so on
arm64 Darwin lowering can define tables for a class whose objects analysis
never marked as made.  Each member function lowered asks again
(`lower/lowering.cpp:510`, `:658`).

**Change.** Record the key function once per completed class, target rule
included; a walk in `storage/` is the wrong home for an ABI rule.

### B3. Facts kept in `Context` side lists and found by scanning (P2)

`linkage_computed` (`rules/basic/linkage.cpp:223`), `conversion_operators`
(`rules/template/instantiation.cpp:2987`), `undefined_uses` (`:2072`,
`linkage.cpp:362`), `comparison_uses` (`instantiation.cpp:286`),
`kept_specializations` (`:675-690`, with an inner loop), `friend_templates`
(`template-declaration.cpp:2924`, `friend-template.cpp:564`),
`refused_constraints` (`template-declaration.cpp:2605`), `defaulted_in_error`
(`instantiation.cpp:88`), `member_enumerator_usings`
(`instantiation.cpp:2333-2346`).  Each is a property of an entity stored
beside it; the cost is entities of that kind times queries.

**Change.** A bit or field on the entity's properties record, or a table
keyed by the declaration.

### B4. Class facts re-walked (P3)

Class completion makes about 14 passes over the members and 10 over the
bases (`rules/class/class-completion.cpp:434-459`); "each data member's
class" is written 11 times there and three more in
`rules/class/implicit-members.cpp:558-669`.  The copy and move members are
found by walking every member at six places (`implicit-members.cpp:452`,
`:488`, `:531`, `:608`, `:701`, `class-completion.cpp:189`).
`Lowering::trivially_destructible` (`lower/initialization.cpp:27-53`)
re-walks at about 30 call sites.  There are
128 `as_data_member()` filters over `members()` in the rules.

**Change.** `Class::data_members()` in the model (the target style already:
`properties(c).data_members`); one completion pass folding into
`ClassProperties`; the copy members recorded when declared.  About -160 lines.

### B5. Which instance member a pattern member became (P2, cost inferred)

`rules/template/instance-bindings.cpp:82-99` answers by name lookup and an
`instantiated_from` comparison, scanning all members for an unnamed one, and
is reached two or three times per named member
(`rules/template/substitution.cpp:355-357`, `:576`, `:600`, `:1033`).
`Substitution::renamed` (`instance-bindings.cpp:52-65`) is a reverse linear
scan over every binding so far, per name substituted.  `Substitution::type`'s
fast exit needs `bindings.empty()` (`type-substitution.cpp:74-76`), so inside
a function body every non-dependent type is rebuilt.

**Change.** The class instantiation records pattern member to instance
member; bindings keyed by declaration; the type fast path gated on "names a
local or a current-instantiation entity".

## C. Simplicity

### C1. `Lowering` carries one function's state in about 60 members (P2)

`begin_function` (`lower/lowering.cpp:388-415`) and `begin_unwinding`
(`lower/exceptions.cpp:37-60`) reset about 40 fields by hand; some 20 more
(`assignment`, `common`, `extending`, `constructing_from`, `copied_array`,
`last_old_left`, `case_*`, `jump_targets`, `pending_tail`, ...,
`lower/lowering.h:1106-1137`) rely on `Restore`.  The generated-initializer
bug of the last review was a field missing from such a reset.
`last_old_left` is a return value passed through a member (set in four files,
read at `lowering.cpp:2760`); `copied_array` is an argument to "the next
variable" (`:1262-1313`).

**Change.** One `FunctionState` reset by assignment and carried with the
`FunctionBuilder &` that 300 signatures pass already; `assign` returns the
old left value.

### C2. Results and modes in object fields (P2)

`Substitution` has five out-flags and about twelve public mode flags
(`rules/template/templates.h:1007-1073`, `:1139-1147`, `:1407-1412`);
`rules.ignored_expansion`, `templates.constraints_undecided` and
`constraints_later` are read after a call
(`partial-specialization.cpp:941-946`, `explicit-specialization.cpp:1193-1208`);
`InitializationRules::conversion_refused`, `narrowed`, `may_fill_flexible`;
`ExpressionRules::template_wrote` is set by callers; `OverloadResolution`
has nine setters.  The mangler steers `equivalent()` by writing
`context.equivalent_by_index` (`lower/mangling.cpp:1685`), one of four such
fields (`context/context.h:727-740`).

**Change.** Result structs for outputs, one options struct at construction,
an options argument to `equivalent`.

### C3. `Context` is one class of about 150 public fields (P3)

`context/context.h:163-2294`.  `Restore` counts: `within` 16, `nesting` 16,
`collecting_obligations` 13, `typename_implied` 7.  The per-function analysis
state belongs in the `FunctionScope` the README already names.

### C4. `storage/model.cpp` (P3)

5,221 lines: 377 functions of five lines or fewer (101 are `return
record().x;`) and, among them, rules: `key_function`, `is_value_dependent`
([temp.dep.constexpr], 122 lines), `is_constructed_elsewhere`,
`is_templated`, `has_internal_linkage`.  The `properties(c).field` style
removes the accessors (about -1,500 lines); the rules move to `rules/` or
`context/`.  `Handle::index()` is public though documented "never a rule":
141 uses in `rules/`, 90 in `lower/`.

### C5. Parameter lists and long functions (P3)

`member_function_call` takes 12 parameters, `named_call` 10, `pass_arguments`
9 (`rules/expression/expressions.h:1028-1034`, `:1248-1254`); `WrittenCall`
and `CallPlace` exist and only some signatures use them.  `ExpressionRules`
has 16 friend classes.  Longest functions:

| Lines | Function |
|---:|---|
| 427 | `Substitution::dependent`, `rules/template/dependent-substitution.cpp:267` |
| 414 | `ExpressionPrinter::print_written`, `context/expression-printer.cpp:244` |
| 378 | `Substitution::statement`, `rules/template/statement-substitution.cpp:251` |
| 332 | `Mangler::expression`, `lower/mangling-expression.cpp:878` |
| 308 | `Lowering::builtin_call`, `lower/builtins.cpp:1120` |
| 293 | `Substitution::type`, `rules/template/type-substitution.cpp:72` |
| 260 | `ExpressionRules::builtin_call`, `rules/expression/builtin-call.cpp:547` |
| 251 | `VariableTemplateRules::variable_template`, `rules/template/variable-template.cpp:69` |
| 245 | `Evaluator::node`, `context/evaluation/expression.cpp:564` |
| 241 | `attribute`, `rules/declaration/attributes.cpp:1286` |

Most are one switch over a kind, which is fine; `variable_template`,
`composed_declarator` (223) and `member_function` (188) are not.

### C6. Dead code and house-rule misses (P3)

- `OverloadResolution::operands_taken` and `Taken`
  (`rules/overload/overload-resolution.h:160-163`, `.cpp:720-746`): no caller.
- `ExpressionRules::call_of` (`rules/expression/expressions.h:257`) and
  `dependent_qualified_call` (`:994`): declared, never defined.
- Lambdas where the rule is plain loops: `initialization.cpp:913-920`,
  `dependent-substitution.cpp:661-673`, `statement/iteration-statement.cpp:596-620`,
  `class/class-completion.cpp:298`.
- `InitializationRules::base_conversion` ([conv.ptr]/3) is called from seven
  expression and overload files through a temporary `InitializationRules`;
  `switch_statement` and `case_constant` are in `iteration-statement.cpp`.

## D. Performance

No timing was done; each is a growth argument from the source.

1. **Constructor and destructor bodies are lowered twice** (P2).  For a class
   without virtual bases the complete-object variant is the base-object body
   lowered again (`lower/lowering.cpp:713-725`; the comment says the back end
   makes no alias; clang emits one).  `guarded_locals` is scanned because of
   it (`lower/static-storage.cpp:660-664`).  An alias, or a C1 that calls C2,
   halves the lowering and the code of every non-inline structor.
2. **Virtual table layouts are rebuilt at every use** (P2): per defined
   virtual function (`lower/lowering.cpp:735-739`), per constructor body
   (`lower/virtual-tables.cpp:392`, `:401`), per VTT entry (`:223`), per
   virtual-base access (`lower/vtable-layout.cpp:152-160`).  Keep the layout
   in `ClassSymbols`.
3. **`Expression::is_value_dependent` is an uncached recursive walk**
   (`storage/model.cpp:689-811`, about 100 call sites); asked at each level
   while an expression is built it is quadratic in depth.  Type dependence is
   cached at interning; compute this one at node creation, as clang does.
4. **Linear memo tables in `Lowering`** (P2): `symbols_of` (25 call sites),
   `complete_constructor` (`lowering.cpp:2643`, per constructor call),
   `implicit_member` (`:285`), `type_infos`, `thunks`, `runtime_symbols` by
   `strcmp`, `thread_variable`, `guarded_locals`, Microsoft's four tables.
   One keyed side table replaces about twelve loops.
5. **`returned_value` initializes twice** before C++23
   (`rules/initialization/initialization.cpp:904-926`): a trapped
   copy-initialization, discarded, then the real one.
6. **Heap arrays as scratch**: 187 function-local `OwnedArray`s in
   `rules/*.cpp` (25 in `argument-deduction.cpp`), the `ps`/`as` pair of
   `deduce_list` allocated per nested template-id per candidate
   (`argument-deduction.cpp:785-790`, `:939-944`, `:1348-1374`, `:1619-1624`);
   a dozen "copied: the table may move" copies of argument lists
   (`function-call.cpp:1623-1626`, `:1556-1562`); the arguments heap-copied on
   each satisfaction-cache miss (`constraints.cpp:396-398`).
7. **Function-template selection** repeats partial ordering each round
   (`rules/template/explicit-specialization.cpp:1145-1153`): quadratic
   deductions in the templates of the name.

## E. Memory

The hot records are tight and their sizes asserted
(`storage/invariants.cpp:80-88`).  Estimates from the field lists:

| Record | Bytes | What could move out |
|---|---:|---|
| `ExpressionRecord`, `storage.h:336` | 36 | nothing |
| `StatementRecord`, `:675` | 24 | nothing |
| `DeclarationRecord`, `:779` | 32 | two bools as bits: 28 |
| `ScopeRecord`, `:817` | 48 | four fields a block scope never uses: -12 to -16 |
| `FunctionRecord`, `:1240` | ~110 | `definition_parameters` duplicates `parameters`: -28 |
| `VariableRecord`, `:1325` | ~80 | a rare record for placeholder, binding, specialization: ~40 |
| `ParameterRecord`, `:184` | 36 | `alias_alignment`, `object_size` aside: 28 |
| `TemplateRecord`, `:1131` | 80 | constraint, guide, partial, friend fields are rare: ~40 |
| `ClassRecord`, `:886` | 160 | regroup the bit-fields |

- **Unit-sized tables for sparse data** (P2): `bit_field_units` is 32 bytes
  for every declaration of the unit from the first bit-field access
  (`lower/bit-field-units.cpp:247`): 16 MB at 500,000 declarations for a few
  bit-fields.  `locals` (`lower/lowering.cpp:400`) and the debug tables
  (`lower/debug-information.cpp:270`, `:295`) have the same shape.
- **`FunctionRecord` holds the declarator's parameters twice**, and its
  writers must update both (`context/context.cpp:2751`, `:2758`).
- `VariableRecord` serves every local, data member, alias and static_assert;
  it is the record where a rare side record pays most.
- `EvaluationResult` (about 230 bytes) is returned by value for each prvalue
  lowered (`lower/lowering.cpp:958`).

Measure with `-fcxx-analysis-statistics` on a header-heavy unit before
choosing; these are sizes, not peaks.

## Carried over from the earlier reviews

Still open: the mangler's `same_encoding` (two fresh encodings on a miss,
`lower/mangling.cpp:1642-1672`); `drop_parameters` without a scoped guard
(57 calls now; 14 in `declarator.cpp`, 11 in `members.cpp`); the aggregate
recovery rule twice (`aggregate-initialization.cpp:534`, `:798`); three walks
for "in namespace std" (now with a fourth user, `declaration/nullability.cpp:23`);
target classification partly in `lower/objects.cpp`.

## Suggested order

1. **Tests for the inferred behaviour**: an awaited operator call (A1), a
   constructor's default argument and parameter class (A2), the key function
   on arm64 Darwin (B2), `overloads_by_object` in an instantiation (A5).
   Each either finds a bug or closes the question.
2. **One call tail and one argument pass** (A1, A2): the largest rule
   duplication, and where the steps already differ.
3. **Linkage and key function recorded by analysis** (B1, B2): removes state
   from both manglers.
4. **Structors once, layouts kept, keyed memo tables** (D1, D2, D4): the
   lowering costs with the clearest growth.
5. **Conversions and reference binding once** (A3, A4).
6. **`FunctionState`** (C1), then result structs for substitution (C2).
7. **Substitution's restated rules** (A5), one at a time.
8. **Records** (E) and `model.cpp` (C4), with the statistics before and after.

Line estimates above sum to roughly -1,300 without `model.cpp`'s accessors
and -2,800 with them.

## Not read

- `rules/`: `basic/` (name lookup, qualified lookup, ADL), `module/`,
  `exception/`, the bodies of `conversion/` other than standard conversions;
  `declaration/decl-specifier.cpp`, `function-definition.cpp`,
  `enum-specifier.cpp`, `structured-binding.cpp`, the coroutine files;
  `initialization/list-initialization.cpp`, `aggregate-initialization.cpp`;
  `template/argument-deduction.cpp` (sampled), `class-deduction.cpp`,
  `template-arguments.cpp`; `expression/` lambda, new and delete, casts,
  member access; `overload/user-conversion.cpp`, `built-in-candidates.cpp`.
- `lower/`: `vectors.cpp`, `x86-builtins.cpp`, `inline-assembly.cpp`, the
  atomic, wide, half, complex and extended-floating files, `coroutines.cpp`,
  `new-delete.cpp`, `back-end.cpp`, `statements.cpp`, `member-pointers.cpp`,
  most of `exceptions.cpp`, Microsoft's tables and types.
- `context/`: `class-layout.cpp` against `microsoft-layout.cpp`,
  `diagnostics.cpp`, `specializations.cpp`, most of `evaluation/`.
- `syntax/` beyond its head.

So duplication between the two class layouts, inside the builtin and vector
lowering, and in lookup is not assessed.
