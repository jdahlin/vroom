# SEMA2-A review (2026-12-24, first half of the sema2 work)

Paths start at `src/frontend/cplusplus/sema2/` in the worktree at c08a8e4ac0. 

## Findings

### DUPLICATION

**SA1 (low) "One order of viable functions" left a second [over.match.best]/2.1 for built-in candidates.**
Commit 2bc34f1feb. `rules/overload/built-in-candidates.cpp:438-466` (`BuiltInOrder::better`) compares the
argument sequences itself ("no argument's conversion worse, one better") instead of `BetterFunction::argument`
+ a verdict; better-function.h:3 says it is "the one order that every choice among functions uses".
Harm: the writable-string rule and any later change to /2.1 in `BetterFunction::better` (better-function.cpp:96-108)
will not reach built-in operator candidates; the two can drift. Fix: give `BetterFunction` a
`better_by_arguments()` (the first three tests of `better`) and call it from `BuiltInOrder`, or state in the
header that built-ins are apart. CONFIRMED by reading (the commit did not touch built-in-candidates.cpp).

**SA2 (low) "The most specialized template of a set" is written three times, beside `best_choice`.**
Not new on the day, but the day's "one order" did not take them: `rules/overload/overloaded-address.cpp:213-226`
(one pass + check), `rules/template/explicit-specialization.cpp:1012-1023` (selection sort, O(n^2) calls of
`more_specialized`, each a deduction), `rules/expression/member-access.cpp:520-526` (best so far only, so
the order of declarations can hide an ambiguity: the same defect 2bc34f1feb fixed for constructors).
`rules/overload/best-choice.h` is the shared place. CONFIRMED the three copies; the member-access
order-dependence is SUSPECTED (settle: three conversion templates A, B, C where C is more specialized than B
only).

**SA3 (medium) #1573 added second and third copies of declaration checks instead of calling the owner.**
Found by listing diagnostics that several rule files emit (247 message texts in `rules/` have more than one
site; 96 of them have a site written on the day). Read and CONFIRMED as the same rule written again:
- [class.virtual]/5 `override` without a function overridden: `rules/class/virtual-functions.cpp:541-552`
  (owner) and again `rules/class/defaulted-comparison.cpp:345-354` (dd474389ba), which needed two new bits on
  every function record (`virtual_written`, `override_written`, storage.h:1213-1214) that only this copy reads.
- a qualified name declared outside its namespace / inside a function: `DeclarationRules::enclosed_by`
  (`rules/declaration/declarator.cpp:166-187`) and the block test (`declarator.cpp:260-263`) are redone for
  class names in `rules/class/class-specifier.cpp:506-532` (c104acbc0e: its own "encloses" loop, the same two
  messages, plus `qualified_in_own_namespace`).
- ref-qualified overloads: `DeclarationRules::overloads_by_object` (`class-specifier.cpp:2575-2598`) and
  `hides_by_ref_qualifier` (`rules/class/virtual-functions.cpp:66-86`, 28d3fe4378/585b82e4bd), same two messages.
- "defaulting this X would delete it after its first declaration": `rules/class/implicit-members.cpp:898-904`,
  `rules/class/defaulted-comparison.cpp:376-380` and `:411-415` (dd474389ba), `rules/declaration/function-definition.cpp:762-768`
  and `:776-782` (c104acbc0e; two identical blocks ten lines apart).
- constructor/destructor names without a type: `class-specifier.cpp:2816-2841` (a5ba3f72c4) and
  `rules/class/friends.cpp:183-187` (09ac1744f8), `friends.cpp:431-437` (c512b078ac).
- also multi-site, not read line by line (SUSPECTED the same): "requires clause differs in template
  redeclaration" (template-declaration.cpp:2623, friend-template.cpp:147 from c512b078ac,
  partial-specialization.cpp:563); "non-templated function cannot have a requires clause"
  (class-specifier.cpp:1612 f66e1a7003, lambda-expression.cpp:235 d98edf5433, concept-definition.cpp:380);
  "redefinition of '{}' as different kind of symbol" (6 sites, friends.cpp:584 new); "class member cannot be
  redeclared" (3 sites, class-specifier.cpp:1093 new); tag mismatch (class-specifier.cpp:966 and :994 f785d93e00,
  enum-specifier.cpp:961, :1217).
Harm: clang's wording or the rule changes in one copy only; each copy has its own preconditions, so the
same program can be accepted along one path (friend, defaulted comparison, class name) and refused along
another. Fix: one function per rule taking (context, where, entities); the copies call it. No new state.

**SA4 (medium) [temp.variadic]/7 is enforced by 36 call sites of `expanded()` and 12 copies of the opposite check.**
f8e11d0bcc, a54e1470fe, 585b82e4bd. `rules/template/unexpanded-packs.h:47-59`; callers in 20 files (statements,
declarators, base clauses, enumerators, attributes, exception specifications, ...). "pack expansion does not
contain any unexpanded parameter packs" is emitted from 12 sites in 8 files (class-specifier.cpp:1142,
friends.cpp:89, member-using.cpp:134, base-initialization.cpp:328, pack-expressions.cpp:27/160,
lambda-capture.cpp:573/641, using-declaration.cpp:55, template-arguments.cpp:510/680/1046).
Harm: a construct that forgets the call accepts an unexpanded pack silently (accepts-invalid, then a
substitution with a pack where an element is expected); every new construct must remember two calls.
Fix: `PackNames` (already one per declaration and statement, declaration.cpp:59, statement.cpp:27) is the
natural owner of the first check: the pack-expansion sites consume the names they expand, and what is left
when `PackNames` ends is the error; one `expansion_of(pattern, at)` helper for the second. CONFIRMED the
call-site count; that a site is missing today is not shown.

**SA5 (low) Three open-addressing tables.** 6e8faefb77 added `model/index-set.h` (own probing, growth at 1/2,
32-bit hash) beside `model/index-map.h` (growth at 3/4, 64-bit hash) and `storage/name-index.h`. A set is a
map without a value: `IndexSet` could be `IndexMap<Unit>` plus the inline eight, or share the table code.
CONFIRMED.

### ARCHITECTURE

**SA6 (medium) Context became the bulletin board of #1573: 17 new lists and 11 new flags through which one rule file tells another something.**
`context/context.h` grew by about 325 lines on the day. New lists: `refused_constraints` (:485),
`parameter_copies` (:529), `kept_specializations` (:613), `undefined_uses` (:704), `class_usings` (:716),
`linkage_computed` (:721), `open_classes` (:724), `block_functions` (:738), `comparisons_declared_before`
(:746), `active_constraints` (:770), `constraint_failures` (:780), `statement_assertions` (:842),
`hidden_defaults` (:873), `block_arrays` (:1296), `ellipsis_constructors` (:1695), `awaited_immediates`
(:1805), and `Storage::specialized_heads` (storage.h:1458). Most are keyed by raw `DeclarationIndex` or by
`Location` and are found by a linear scan:
- facts of ONE entity kept as a unit-wide list: `open_classes` (a class whose access is off; scanned in every
  `AccessRules::in_member_or_friend`, `rules/class/access.cpp:146-153`), `linkage_computed`
  (`rules/basic/linkage.cpp:223`), `comparisons_declared_before` (`defaulted-comparison.cpp:369-376, 399-402`),
  `ellipsis_constructors` (`inheriting-constructors.cpp:197`), `specialized_heads` (`storage/model.cpp:3986`,
  per mangled template), `kept_specializations` (`rules/template/instantiation.cpp:583`). The record of the
  entity is the owner (a bit on the class, an `Optional<DeclarationIndex>` on the template record), as
  585b82e4bd already did for `without_linkage` and `used_undefined`.
- a result passed sideways: `block_functions` is how `DeclarationRules::block_function` tells
  `StatementRules::declaration_statement` what it declared (`rules/statement/declaration-statement.cpp:26, 50-57`
  compare the list's size before and after; nothing ever truncates it); `refused_constraints` is matched by
  `Location` equality (`template-declaration.cpp:2468-2475`).
Harm: none of these has an owner type; lifetime (unit, function, block, trial) is implied by who happens to
truncate; a rule reading a list cannot tell whether it was filled under a trap. Fix: per-entity facts into
the entity's record; sideways results as return values; what is a stack gets a guard class like
`ConstraintFailuresSince`. CONFIRMED by reading each list's uses.

**SA7 (medium) `constraint_failures.assignments`: "one owner" is one struct, six hand-kept marks.**
bd7f27e7c5, 585b82e4bd. KNOWN in part: REVIEW-sema2-simplicity.md section 2 asked for the explanation to travel
with the result; 585b82e4bd grouped the state instead, and this is what is left. The guard `ConstraintFailuresSince` (`rules/overload/overload-resolution.h:16-45`) is
used by `OverloadResolution` alone; the same mark/truncate is done by hand in `rules/template/constraints.cpp:490-498`
(connectives), `:1048` (checked constraints), `:289-305` (`explain_assignments(start)`),
`rules/declaration/static-assert.cpp:148`, and the counters are bumped from `argument-deduction.cpp:580`,
`alias-deduction.cpp:163`, `class-deduction.cpp:682`. An atomic constraint false by an assignment that is
checked outside those five (a requires-clause of a class template specialization asked from a
type-specifier, a concept-id in a constant-evaluated condition) appends and nobody truncates.
Harm: stale explanations attach to the next diagnostic that reads the list from an older mark, and the list
grows for the unit. Fix: every reader takes a `ConstraintFailuresSince`; `explain` is its member.
SUSPECTED for the leak (settle: count `assignments.size()` at the end of a unit that evaluates
`std::assignable_from<int&, S>` in an `if constexpr`); CONFIRMED that the marks are by hand.

**SA8 (medium) Overload resolution's arity rule reads an ambient "aggregate candidate".**
d9293b7d19. `rules/overload/overload-resolution.cpp:33-42` (`viable_by_count`) and
`rules/template/argument-deduction.cpp:366` read `context.within.aggregate_candidate` (context.h:146, a raw
`Optional<DeclarationIndex>`) that `rules/template/class-deduction.cpp:108-114` sets while it resolves.
The candidate already carries `Candidate::guide == GuideKind::Aggregate` (better-function.h:22).
Harm: [over.match.viable]/2 has a special case for one caller that every call's every candidate tests, and
any overload resolution nested in that deduction (conversions of the initializers) runs under the same
ambient value. Fix: pass the candidate (or its `GuideKind`) to `viable_by_count` and to `PackDeduction`.
CONFIRMED.

**SA9 (low) Per-rule bits on the shared function record.** dd474389ba, edb51ce9ab, f785d93e00, a8693f73b7:
`virtual_written`, `override_written`, `ill_formed_comparison`, `comparison_reported`,
`comparison_redeclared`, `return_known`, `body_failed`, `non_literal_variable` (storage.h:1213-1245). Five
serve defaulted comparisons alone. No growth in bytes today (bit-fields, 32 one-bit flags), but
`FunctionRecord`, `DeclarationRecord` and `SpecializationRecord` have no `static_assert` on their size in
`storage/invariants.cpp:80-83` (Expression, Statement, Template and Class records do), so the next bit that
crosses a word goes unnoticed. Fix: add the asserts; keep comparison state in one small side record.

**SA10 (low) The two "split by steps" commits and "name the steps" grew the code.** eb21973619 (+272 lines net,
by its own message), f718a44f6d (+224: 726 added, 502 removed). Behaviour-preserving and easier to read, but
against "refactors should cut lines"; `rules/declaration/simple-declaration.cpp` is still 2,400+ lines and
`rules/class/class-specifier.cpp` 2,800+, both of which every #1573 commit then added to. Only skimmed.

**SA11 (low) The parser asks which analysis runs.** c7b2cd8d78, 585b82e4bd:
`parser/declaration/attribute-specifier.cpp:64` (`tokens.files.behavior.sema2`) decides how `annotate` and
thread-safety attribute arguments are parsed. A migration state, but it is a new coupling made on the day:
the syntax tree of one source now differs by `-fsema2`. KNOWN in spirit (doc/PLAN-sema2-migration.md).

### OWNERSHIP

**SA12 (medium, SUSPECTED) A block-scope redeclaration edits the function's shared parameter records until the block ends.**
4ae61f67ef. `Context::hide_default_arguments` (`context/context.cpp:712-728`) clears `has_default` and
`default_argument` in `storage.parameters` of the function itself; `~BlockScope` (context.h:2261) puts them
back from `hidden_defaults`. While the block is open every reader of that function sees no default
arguments, not only lookups from that block: an instantiation made at a use inside the block (a function
with a deduced return type, a constexpr function needed for a constant), a lambda's or local class's member
analysed later but before the block ends, a default member initializer.
```cpp
void f(int = 1);
template <class T> auto g(T) { f(); return 0; }   // ::f's default, [temp.res]
void h() { void f(int); g(0); }                    // g<int> is instantiated inside h's block
```
Expected (clang): accepted. By reading, `f()` in `g<int>` finds no default. Settle: compile this with
-fsema2. Fix: keep the hidden set in the block scope's lookup entry (the declaration found in the block
carries its own default set, [dcl.fct.default]/4), not in the function's record.

**SA13 (low) `block_functions`, `block_arrays`, `refused_constraints`, `class_usings`, `linkage_computed`,
`ellipsis_constructors`, `kept_specializations`, `comparisons_declared_before` are never cleared.** They live
as long as the Context (one translation unit), so nothing leaks into the next job, but entries made under a
`Diagnostics::Trap` (a SFINAE trial that declares or instantiates) stay: e.g. `open_classes.append`
(`rules/template/friend-template.cpp:184`) turns access control off for a class for the rest of the unit
even when the friend declaration was analysed in an instantiation that failed. SUSPECTED for the trial case.

### PERF

**SA14 (medium) A friend defaulted `operator<=>` walks every declaration of its namespace.**
dd474389ba. `rules/class/defaulted-comparison.cpp:311-316`, in `ComparisonRules::declare_equality`:
`for (Declaration d : from.scope())` looks for an `operator==` declared before, where `from.scope()` of a
friend is the enclosing namespace. n = all declarations of that namespace (std or the global namespace:
10^4 to 10^5 in a unit with the library's headers), paid for each class with
`friend auto operator<=>(const X&, const X&) = default;` and no `operator==`, and for each specialization of
such a class template. Fix: `context.lookup_in(from.scope(), equality)` (the name index), then
`same_parameters`. CONFIRMED by reading; not measured.

**SA15 (medium) A constraint false "by assignment" is never answered from the satisfaction cache.**
bd7f27e7c5. `rules/template/constraints.cpp:113-115` and `:389-392`: a published answer is returned unless it
is `Satisfaction::UnsatisfiedByAssignment`, "explained by its check, made again". So every later ask of the
same (template, arguments) substitutes and evaluates the whole constraint again, to refill
`constraint_failures.assignments` in case a diagnostic wants it. n = asks of `std::assignable_from`-like
concepts with the same arguments that are false (output-iterator and `indirectly_writable` overload sets
ask them per candidate, per call). Fix: return the cached answer; recompute only on the path that prints
(the candidate note, the static_assert), which is already cold. CONFIRMED by reading.

**SA16 (medium) Every use of a function runs `LinkageRules::computed`.**
08865fbbf9. `rules/template/instantiation.cpp:182` (`TemplateRules::use`, each call or naming of a function
outside a template) calls `rules/basic/linkage.cpp:201-217`: for each type argument of the function's
specialization, `named_type(bound_type(...))` and a climb of the enclosing scopes, to find unnamed classes
for one clang diagnostic (a typedef name for linkage given after the linkage was computed). n = uses x
template arguments x nesting depth, in the hottest path of template-heavy code; the result is appended to
`linkage_computed` without a "seen" test, once per use. Fix: do it when the specialization is made (once),
or mark the unnamed class with a bit and drop the list. CONFIRMED by reading; not measured.

**SA17 (low-medium) `awaited_immediates` grows by one per call of a constexpr function not yet defined, and its check restarts.**
c7b2cd8d78. `rules/expression/constant-expression.cpp:578-592`: every call, construction or naming of a
`constexpr` function that is a specialization, instantiated or inherited and has no body yet is appended
(`function-call.cpp:1631, 1782`, `constructor-call.cpp:490`, `constant-expression.cpp:561, 820`); with
libc++ or libstdc++ in C++20 that is most calls of library templates, since definitions are made at the
end of the unit. `check_awaited` (:597-613) walks the list at the end and sets `next = 0` after each
escalation: n x (escalations + 1). Memory: about 40 bytes an entry, never released. Fix: record only when
the callee could still become immediate (its template has an immediate-escalating expression, or the
unit has a consteval function at all), and continue instead of restarting (keep a "changed" flag per pass).
CONFIRMED the append condition by reading; the count in a real unit is not measured.

**SA18 (low) `class_scope_specialization` on every function specialization made and defined.**
61db89cc0b. `rules/template/instantiation.cpp:567-600`, called from `instantiate_definition` (:480) and
from `argument-deduction.cpp:1988` for each specialization of a member template of a class template's
specialization: copies the arguments to scratch, one hash lookup, then a walk of `kept_specializations`
with a `Substitution` per entry of the same template. Needed only when the class template holds a
dependent explicit specialization ([temp.expl.spec]/2, rare). Fix: a bit on the member template's pattern
set where `kept_specializations.append` is (explicit-specialization.cpp:715); ask it first.

**SA19 (low) Smaller scans that are bounded today but not by construction.**
`Context::first_in_class` (`context/context.cpp:2146-2159`, c104acbc0e): quadratic in the using-declarations
and typedefs of one class. `ConstantMemory::part_ended` (`context/evaluation/memory.h:96-103`, a8693f73b7,
narrowed by 585b82e4bd): every assignment in a constant evaluation (`object.cpp:1219`) scans all ended
parts, without an early exit; a constexpr container that destroys members (not whole array elements) pays
n x stores. `Expression::lists_two_pointers` (`storage/model.cpp:781-791`): walks the class's members for
every two-element aggregate whose second element is a literal, in lowering and in the evaluator.
`OverriderSearch::known` (`context/overriders.cpp`, 6e8faefb77) is a linear list in the commit that
introduced `IndexSet` for exactly this.

### MEMORY

**SA20 (low) Record growth on the day is small; the lists are not.** Records: `DeclarationRecord` +4 flags
(bit-fields since 585b82e4bd), `ClassRecord` +6 bits (44 one-bit flags), `FunctionRecord` +8 bits (32),
`SpecializationRecord` +`uint16_t default_arguments` in padding (storage.h:1151), `ClosureRecord` +`packs`,
`constexpr_`, `element` (an `Optional<uint32_t>`: 8 bytes), a new `ClosurePackRecord` table: closures are
few. None grows a hot record by a word, by reading; there is no `static_assert` to keep it so (SA9).
Unbounded per unit: `awaited_immediates` (SA17, the only one that scales with calls), `undefined_uses`
(one per undefined entity used, 12 bytes: every library function declared and called), `linkage_computed`
(per use, no dedup, but only for unnamed classes). About 20 new `OwnedArray` locals and members in rules are malloc'd where
a `ScratchFrame` would do (e.g. `rules/template/partial-specialization.cpp` `deduced`, `longer`, `shorter`,
`kept` from 28d3fe4378/88baf7e900; `argument-deduction.cpp` `specified`, `functions` from edb51ce9ab) against
169 new `ScratchFrame` uses: the minority, but in deduction's path.

### CORRECTNESS (tripped over, not hunted)

**SA21 (low, SUSPECTED) `first_in_class` stops at an entry of an older class.** c104acbc0e,
`context/context.cpp:2148-2152`: the backward scan breaks at `earlier.of.precedes(one.of)`. If a class
declared earlier (a class template's specialization) has its member using-declarations analysed while a
later class is being defined, its entries sit between the later class's and end the scan: a repeated
using-declaration of the later class is taken as the first. Settle: `struct X { using B::f; S<int> s; using B::f; };`
where `S<int>` (declared before X) has a member using-declaration.

**SA22 (low, SUSPECTED) `lists_two_pointers` recognizes a `std::initializer_list` by shape.** 120e089df0
`storage/model.cpp:781-791`, read by `lower/initialization.cpp:668` and
`context/evaluation/class-object.cpp:220`: an aggregate of two arguments whose second is an integral
literal, of a class with exactly two pointer members, has its second member computed as "the array's end".
The analysis that built the aggregate knew it was an initializer_list of the two-pointer (Microsoft)
form; lowering and the evaluator guess. A user aggregate cannot have an integral literal initialize a
pointer without a conversion node, so no wrong code is shown; the guess is the defect (ARCHITECTURE: a fact
guessed downstream). Fix: an expression kind or flag set where it is made.

SA12 above is also a suspected rejects-valid.

## Commit log

Honest coverage: 6 read in full, 9 read in part (the headers, context/, storage/, model/ hunks and the
hunks a finding touches), 30 only skimmed (message, file list, all context.h/storage.h/model changes by
blame, added loops, added lists, added statics and duplicated diagnostics by scan; rule bodies not read
line by line).

- cdfe4215cf ok (read in full; superseded the same day by 6e8faefb77's IndexSet)
- 2bc34f1feb SA1, SA2 (better-function.* read in full in the current tree; callers' hunks skimmed)
- b4b23faa96 ok (read in full)
- 0792272512 ok (read in full)
- 6e8faefb77 SA5, SA19 (read in part: context/, model/, storage/, index-set.h; rules hunks skimmed)
- eb21973619 SA10 (only skimmed: a split, 1,954 lines)
- a32e5a46fe ok (sema2 part read in full; parser part skimmed)
- f718a44f6d SA10 (only skimmed)
- 8510fc4e95 ok (read in part, about 60%; `redeclared_in_module` is wired into 7 redeclaration sites: see SA3's cause)
- dd474389ba SA3, SA6, SA9, SA14 (read in part: defaulted-comparison.cpp)
- d98edf5433 SA6, SA16; its `without_linkage` list fixed later by 585b82e4bd (read in part: linkage.cpp)
- 8d5eecdcd3 only skimmed
- f8e11d0bcc SA4 (only skimmed: 2,566 lines; unexpanded-packs.h and the state read)
- c55a431782 only skimmed
- 8930f51ba8 only skimmed
- 08865fbbf9 SA6, SA16 (read in part: linkage.cpp)
- 32a7ec5da5 SA6, SA13 (`open_classes`; read in part)
- bd7f27e7c5 SA7, SA15 (read in part: constraints.cpp)
- 4ae61f67ef SA12 (read in part: hidden defaults, BlockScope)
- 7e3799f058 only skimmed
- 3ecf8f947c only skimmed
- 752790610a only skimmed
- 28d3fe4378 SA3 (ref-qualifier copy; only skimmed otherwise)
- 09ac1744f8 SA3 (only skimmed: 1,504 lines)
- 27f3cfd6e8 only skimmed
- a5ba3f72c4 SA3 (only skimmed)
- c512b078ac SA3 (only skimmed)
- 120e089df0 SA22 (only skimmed)
- a54e1470fe SA4 (only skimmed)
- edb51ce9ab only skimmed
- c7b2cd8d78 SA11, SA17 (read in part: constant-expression.cpp)
- 0e8592e10a SA6 (`specialized_heads`; only skimmed)
- 61db89cc0b SA6, SA18 (read in part)
- f66e1a7003 only skimmed
- 4ba2e8a876 SA6 (`refused_constraints`; only skimmed)
- ded5d8a97e ok (read in full: a rename)
- d9293b7d19 SA8 (read in part)
- 16c0d25213 only skimmed
- 88baf7e900 SA6 (`block_arrays`; only skimmed)
- 177f53e01e SA6 (`ellipsis_constructors`; only skimmed)
- 6c15d8a63d SA6 (`active_constraints`: a proper stack, ok; only skimmed)
- c104acbc0e SA3, SA19, SA21 (read in part: constructor-call.cpp, class-specifier.cpp)
- f785d93e00 SA3 (only skimmed)
- a8693f73b7 SA19 (only skimmed)
- 585b82e4bd SA7; fixed `pack_named` ownership (PackNames), the `without_linkage`/`used_undefined` lists and
  the overridden-functions walk of earlier commits (message and context.h/storage.h hunks read; rest skimmed)
