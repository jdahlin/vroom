# SEMA2-B review (second half of 2026-12-24, src/frontend/cplusplus/sema2/)

Paths are relative to src/frontend/cplusplus/sema2/ in the worktree at c08a8e4ac0 unless they start with src/.

## Findings

### ARCHITECTURE

**SB-1 (high) A closure's owner and number are decided in four mechanisms, patched per context**
Commits 3dbcd2e543, 27a9cdbaf9, 1525b528a9, dfc81ec264, 5b6f3dab38, 3d9dc7d67d (and 1e5fd39688 of 12-22, 88aa9e08c8 of 12-25).
context/closures.cpp:33 (declare_closure: the enclosing function), :253 closures_written_in, :272 closures_as_their_patterns,
:288 closures_before; lower/lowering.cpp:452 number_closures + context.h:1754 named_early; lower/mangling.cpp:462-476 (the number, by
walking `previous`), lower/linkage.cpp:197 unit_local_number.
The owner (`ClosureRecord::context`, `previous`, `default_argument_of`, `unit_local`) is not set where the closure is made. Each rule
that may contain a lambda brackets its work with `ClosureIndex closures = context.next_closure(); ... context.closures_written_in(closures, X, ...)`:
14 bracket pairs today (class-specifier.cpp:2191/2214, 2954/2965; simple-declaration.cpp:1647/1725; template-declaration.cpp:1373/1379;
instantiation.cpp:402/419, 731/735, 1505/1510, 1545/1553, 2238/2275, 2441/2450, 3139/3228; variable-template.cpp:582/631, 675/681;
lambda-expression.cpp:384/394/443, closure-type.cpp:80/143). The sweep is "every closure made since `first` that has no context yet
becomes X's". Each of the day's six closure commits added one more bracket or one more exception (default argument of a member, of a
member template, of a friend, of a lambda's own parameter; local class; rebuilt expression; `closures_before` relinks the list after the fact).
Harm: (a) a new context that can hold a lambda and has no bracket silently gets a unit-local `$_N` name or the wrong owner: this is
exactly the bug class fixed six times in one day (double definitions, internal instead of weak symbols); (b) the sweep is by index
range, so any closure made in the interval by an unrelated nested analysis that did not assign an owner itself is claimed by X
(SUSPECTED: a lambda in a template argument/decltype of another entity instantiated inside the interval); (c) an early `return` between
the pair skips the assignment (benign on failure paths only as long as every such return is a failure); (d) the number itself has three
sources: the `previous` chain walked by the mangler, `unit_local_number` assigned lazily in the order lowering first asks, and
`named_early`/`number_closures` which forces that order to imitate clang (order-dependent). TODO.md:111-113 already lists three
wrong-number cases (KNOWN symptoms).
Smallest fix: one scoped owner in Context (`ClosureOwner scope(context, entity, parameter)`, a Restore of "current closure context")
that declare_closure reads when it makes the record, so that owner/previous are set at creation; brackets and closures_written_in go;
closures_before becomes "insert before" at creation; unit-local numbers assigned at creation in source order (drops named_early).
Confidence: CONFIRMED by reading (structure); the wrong-claim case (b) SUSPECTED.

**SB-2 (medium) Bit-field access units: a second description beside the C walker's, rebuilt in lowering from offsets**
87eda9885c, c987918e0e. lower/bit-field-units.cpp (250 lines), lower/lowering.cpp:3836-3888;
src/codegen/walk/expression.cpp:770 walk_bitfield_unit_find_t.
Within sema2 there is one description of the unit (BitFieldUnit from divide_bit_fields; constant evaluation works on bits and needs none;
layout does not record units). But (a) the division re-derives layout facts in lowering (bases_end, tail padding, unnamed bit-fields,
barriers) by walking the class again after class-layout.cpp/microsoft-layout.cpp placed the same members: the layout pass is the owner
of "where a run of bit-fields starts and ends" and could record the unit per member as it places them; (b) the C front end's walker
decides "clang's access unit" by a different, per-access rule (type size doubled until the field fits), so C and C++ now give different
units for the same struct (visible in data races/volatile accesses and in store widths at struct boundaries); (c) bit_field_place
(lowering.cpp:3854) overrides the unit again ("its own bytes if they are an aligned integer", "wider than a register: the field's own"),
and packed/wide fields go to four more hand-written paths (packed_bit_field_value, store_packed_bit_field, load_wide_bit_field,
store_wide_bit_field) that compute bytes from bit_shift/bit_width directly. So "which bytes does an access touch" has one table plus
five local rules in lowering.
Fix: record the unit (start, bytes, volatile container) on the member at layout time; one `bytes_accessed(field, volatile)` in lowering
that all five paths use; when the C walker is retired or shares, take the same table.
Confidence: CONFIRMED.

### OWNERSHIP

**SB-3 (low) State still saved and put back by hand after fdf002f2af**
fdf002f2af moved the hand-written cases to Restore/Deeper (449 uses in the tree now). doc/PLAN-sema2.md:311 says "A rule never
assigns the state and restores it by hand"; left by hand in the current tree: lower/lowering.cpp:1371-1413 (`this_value`, restored on
two return paths by hand; a third return added later would leak the constructor's `this` into the caller), :1441-1449 (`this_value`),
:862-868 (`block_bytes`); lower/mangling-expression.cpp:536-539 and :1031-1034 (`callee_arguments`); lower/mangling.cpp:564-568
(`derived_tags` moved out and back by hand next to two Restores, because Restore<T> copies); context/context.cpp:1014, :1421, :2601-2642
(`current`, `c_language`); rules/expression/lambda-expression.cpp:50-53 and rules/template/template-declaration.cpp:126-154
(`nesting.member_defined`: a Restore plus two hand assignments; `Restore(place, place)` is used where `Restore(place)` is meant).
None is wrong on today's paths (each was read for early returns). Fix: Restore at each; a move-only Restore for OwnedArray.
Unwinding: sema2 reports errors by return (Failed/Checked); there is no longjmp inside it. VBUG, out-of-memory and the stack-fault path
longjmp to the job's jmp_buf (src/common/fail.cpp:36,74; src/driver/job.cpp:1221,1247) across sema2's frames: no Restore runs, which is
harmless because the Context dies with the job, and sema2 has no thread_local or static mutable state (grep: none). What does leak on
that path is every malloc-backed OwnedArray/ScratchFrame/Table of the Analysis (src/include/frontend/cplusplus/owned.h:46-66), in vccd
for the life of the worker: pre-existing, not of this day. Confidence: CONFIRMED (hand sites), SUSPECTED (size of the leak in vccd).

### MEMORY

**SB-4 (medium) bit_field_units is a dense table over every declaration of the unit**
c987918e0e. lower/bit-field-units.cpp:246 `units.resize_zeroed(context.next_declaration())`; lower/lowering.h:991; BitFieldUnit is
4 x uint64_t = 32 bytes (bit-field-units.h:15-24).
The first access of any bit-field that is not an aligned integer of its own allocates and zeroes 32 bytes per declaration of the whole
translation unit (parameters, locals, instantiated members: 1-3 M declarations in a libc++-heavy TU = 32-96 MB touched) to hold units
for a few dozen members; and every later class whose division runs calls resize_zeroed again. start/bytes fit in uint32_t+uint8_t.
Fix: keep the unit in the DataMember's record (two small fields) or an IndexMap keyed by member (model/index-map.h exists).
Confidence: CONFIRMED by reading (table type and resize); the TU's declaration count is an estimate.

### PERF

**SB-5 (low/medium) Linear scans over all closures of the unit**
5b6f3dab38, 1525b528a9. context/closures.cpp:169 closure_in (called per instantiated typedef-of-lambda, closure-type.cpp:425) and :240
last_closure_in (called by closures_written_in for every class entity whose bracket made a closure, recursing to the pattern) scan
`storage.closures` from the start. n = closures in the TU (tens of thousands with ranges/algorithms code); the mangler's number
(mangling.cpp:466-474) is also O(closures in the context) signature comparisons per mangled name, each comparing parameter lists.
Fix: falls out of SB-1 (last closure per owner kept in the owner's record, as functions already do with `last_closure`).
Confidence: CONFIRMED.

### DUPLICATION

**SB-6 (low) "a function, or a function template's pattern" unwrapped by hand ~30 times; two loops of it side by side**
f3cc8d630a added `names_functions` (rules/expression/function-call.cpp, static) next to `names_non_static_member` (:644), the same loop
with another predicate; LookupResult::all_functions (storage/model.cpp:2319) is a third, weaker variant ("function or any template").
`pattern()->as_function()` occurs 55 times in sema2 (argument-deduction.cpp 15, function-call.cpp 7, class-deduction.cpp 5).
Harm: the three predicates disagree on a class template in the set (all_functions says yes, names_functions no), which member_call and
qualified_name_call then treat differently. Fix: `Optional<Function> Declaration::function_or_pattern()` in the model and use it.
Confidence: CONFIRMED.


**SB-7 (medium) `Context::used_by` and `defer_access`: written by rules, put back by whoever is around**
fdf002f2af, 4edb61fff7, a20b4c6c35. context/context.h:500-510; 30 assignments `context.used_by.entity = ...` / `.region = ...` in rules
(simple-declaration.cpp:473,835; function-definition.cpp:116,201; template-declaration.cpp:1667,1755,2117,2197,2262,2591,2654,2782,2823;
explicit-specialization.cpp:314,345,430,573,625,847; friends.cpp:450-451; enum-specifier.cpp:268; class-specifier.cpp:500,1252;
instantiation.cpp:439,2212); defer_access set to false by hand at simple-declaration.cpp:490, template-declaration.cpp:57,62,2324.
The scoped-state commit made DeferredAccessCheck/DeferredHeadAccess/ConceptScope restore `used_by`, but the value is still assigned by
inner rules that do not own it: the contract is "some DeferredAccessCheck is around me" (context.h comment says so), which no type
checks. A writer reached without one around (enum-specifier.cpp:268 has none in its file; it relies on every caller) leaves the entity
or class region in force for the following declarations: names are then access-checked as a previous declaration's friend/member
(accepts-invalid, silently). SUSPECTED for a concrete path; what settles it: list the callers of EnumerationDefinition's and
function_declarator's writers and check each has a DeferredAccessCheck in its frame.
`defer_access` shows the cost already: fdf002f2af turned `context.defer_access = false` into `deferring.end()` (back to the outer value)
in a commit described as scoped-state only; inside a lambda body the outer value is true, so private members were accepted until
4edb61fff7 put the hard `= false` back at four places. The three owners of the flag now end differently: DeferredAccessCheck::collected()
(rules/class/access.cpp:49) restores the outer value, DeferredHeadAccess::collected() and init_declarator set false. Whether the first is
the same accepts-invalid in a nested position (a declaration inside a lambda in a template-head default) is SUSPECTED.
Fix: DeferredAccessCheck gets `declares(entity)` / `in_region(scope)` / `names_collected()`; rules call those on the object they were
handed (function-definition.cpp:106 already passes it), and Context's fields become private to it.
Confidence: CONFIRMED (structure, the regression and its fix), SUSPECTED (a live accepts-invalid).

### ARCHITECTURE (continued)

**SB-8 (medium) The twelve "long functions split" commits: clear steps, but +924 lines net and no shared structure gained**
f3cc8d630a, 0ea1aa5243, e0bbf0ed5e, 648efd4bf3, 3184aacf95, 9de423c6c5, 619ffeb322, 2d056332dd, f35f328bda, b796d965fe, 86e53c1551,
eb219715a2. Numstat outside tests: 3,397 lines added, 2,473 removed (+37% on the text touched). Examples (current tree, lines of the
function bodies): function_call 429 -> 59 plus ten pieces = 407 (rules/expression/function-call.cpp:798-1250); instantiate_member
~260 -> 49 plus seven pieces = 319, instantiate_class with its three pieces 195 (rules/template/instantiation.cpp); new_values 117 -> 99
plus five pieces = 224 (rules/expression/new-expression.cpp).
What is good, checked: the pieces take typed inputs, not a bag (WrittenCall 5 fields, WrittenFunction 6, WrittenParameter 8,
QualifierNames a class with 6 members; deduce_* take (P, A, deduced)); no preamble is duplicated beyond `Location at = member.where()`
(6 times in instantiation.cpp) and `SyntaxElement id = written.meaning.id` (5 times in simple-declaration.cpp). Pure moves: e0bbf0ed5e,
2d056332dd and f35f328bda were compared statement by statement (script over the diff: every removed statement reappears modulo
`variable->` -> `pattern.` renames and `return x.failure()` -> `return x`); f3cc8d630a by reading, with exactly the two changes its
message declares (one lookup instead of two for a qualified template-id; a dead condition dropped); 648efd4bf3 declares one (a class
completed once, not twice). f35f328bda introduced InstantiatedBase with uninitialized members: fixed by 2700bcdac2 and b796d965fe.
What is not good: (a) the house rule "refactors must cut lines" is missed by every one of the twelve; the growth is headers,
re-declared locals and a comment per piece; (b) the splits stop at the callers of the real parameter bags: member_function_call
(rules/expression/expressions.h, 12 positional parameters, 134 lines, three call sites pass `none_value, none_value, true, x`),
template_id_call (8 parameters, 119 lines), substituted_body (136), new_expression (153) are untouched and are now the largest
functions of their files; (c) the waiting/dependent-call construction is still written three times (waiting_call,
waiting_qualified_call, member_call: Lambda capture check + DependentMember/UnresolvedName node + dependent_call).
Fix: next round should start from the callee side: a `MemberCall` struct for member_function_call's 12 parameters removes lines at
every call site, and one `dependent_named_call(call, target)` serves the three waits.
Confidence: CONFIRMED (counts by git numstat and by reading).

**SB-9 (low) Checks the caller must remember: defaults_to_the_end, constant_evaluated, oblige_each, c_declared**
29bc6b6c22, 9125b076c0 ((void)defaults_to_the_end at six sites: class-specifier.cpp, friends.cpp, friend-template.cpp,
simple-declaration.cpp, lambda-expression.cpp, instantiation.cpp); 5d195a80f9, f7abc5de43 (ConstantExpressionRules::constant_evaluated
called by hand after each kind of constant expression: bit-field width, enumerator, noexcept, static_assert, immediate, initializer);
bca24e7062 (oblige_each after two argument-list rules). Each rule is right where it is called and absent from the next place that
forms a parameter list or evaluates a constant: the two default-argument commits are the second one fixing the sites the first one
missed (friends and lambdas). Fix: [dcl.fct.default]/4 belongs where the ParameterList is made (Context::parameter_list / add_parameter's
end), and "this expression was constant-evaluated" where the evaluator is entered for a manifestly constant-evaluated expression.
Confidence: CONFIRMED (sites), SUSPECTED (a context still missing today).

### PERF (continued)

**SB-10 (medium) Conversion functions of a class recomputed by a walk of all bases on every question**
a46fa2ffd8 (gave the walk a per-question memo; the answer is still not kept). rules/overload/user-conversion.cpp:71-110 `visible()`,
called from has_conversions (rules/expression/overloaded-operators.cpp:305, for each operand of class type of each operator
expression), built-in-candidates.cpp:183, member-access.cpp:483, delete-expression.cpp:46 and each implicit conversion from a class
(user-conversion.cpp:147,269,385). Each call looks up the conversion-function name in the class and every direct and indirect base, with
one heap OwnedArray per base level. n = bases of the class (CRTP stacks of 5-30 in libstdc++/ranges/Eigen-like code) times every
operator expression and class-typed argument conversion in the TU; almost every answer is "none". The same commit shows the cheaper
shape for another property (Class::has_undestroyable_subobject, recorded at completion).
Fix: one bit at class completion, "declares or inherits a conversion function (or a conversion function template)", tested first.
Confidence: CONFIRMED by reading; not measured.

**SB-11 (low/medium) Side tables scanned linearly by the mangler; a parameter analysed twice for its symbol**
3222db67a7. context/context.cpp:664-682 (`written_parameter(Location)`, `written_by_alias(Type)`: loops over
`written_parameters` / `types_by_alias`, context.h:1606,1615), read at lower/mangling.cpp:2148,2275; filled by
rules/declaration/declarator.cpp:2357-2388 (keep_aliases reads the parameter's decl-specifier-seq and declarator a second time under a
Trap) and rules/template/argument-substitution.cpp:221. n = parameters of templates whose non-dependent type is written through an
alias template with dependent arguments (enable_if_t-style parameters: thousands per libstdc++/libc++ TU); each type written inside
such a parameter scans the whole table, and written_parameter is a VBUG (job abort) when the Location key is not found.
Fix: key both by index (IndexMap exists: model/index-map.h): the Parameter record can hold the written type's StoredType directly
instead of a flag plus a table keyed by Location.
Confidence: CONFIRMED (scans), SUSPECTED (table sizes on real TUs).

**SB-12 (low) A heap copy of the deduced set per parameter/argument pair in deduction**
dfa53fb441, ad1db15a0e. rules/template/argument-deduction.cpp `deduce_completing`: `OwnedArray<Deduced> before` is malloc'ed and filled
whenever P is a reference/pointer to a specialization of the argument's own template (`operator==(const X<T>&, const X<T>&)`,
every iterator and string operator candidate): one malloc/free per such pair per candidate in overload resolution. Fix:
ScratchFrame<Deduced> (context.scratch), as the function's other temporaries. Confidence: CONFIRMED.

**SB-13 (low) Other linear scans added on the day** (each small n today; listed once)
lower/back-end.cpp:157 `constant_words` compares every constant vector made so far (72 bytes each) per vector constant
(04b529dc6e; n = distinct vector constants, large in SIMD-heavy TUs such as Highway/Skia opts);
rules/basic/linkage.cpp `c_candidates` scans `context.namespaced_c` for each declaration checked at global scope (e048879f59; n = C
linkage entities declared inside namespaces); lower/static-storage.cpp `named` loop over `named_locals` per static local (908e58fcde).
Confidence: CONFIRMED.

### DUPLICATION (continued)

**SB-14 (low) "derived ABI tags by a trial write" implemented twice in one day**
1e03fa3211, 3dc41b4d26. src/frontend/cplusplus/abi/itanium/mangling/names.cpp:364-410 (ItaniumMangler::find_derived_tags) and
sema2/lower/mangling.cpp:1739-1798 (Mangler::find_derived_tags): the same new algorithm (write the type, note the tags used, rewind,
write the encoding, subtract), same field names (derived_tags, finding_tags, plain_signature, written_tags), 200 and 310 changed lines.
The two manglers are the known migration state; this is new logic added to both. The shared place exists
(src/include/frontend/itanium/, which both use for the writer and tables): the tag bookkeeping (used/spelled lists, truncate, subtract)
is independent of the entity model. Low because the sema1 mangler is on its way out. Confidence: CONFIRMED.

**SB-15 (low) Eight private "each class once" walkers**
a22be1c697, a46fa2ffd8, 41782fbd40, 8708861417. PassedClasses, UniqueBits, ComparedClasses (rules/expression/expressions.h),
BaseConversions (overload/user-conversion.h), `asked` (storage/model.cpp const_default_constructible), `without`
(conversion_introduced), `refused`/`met` (rules/class/access.cpp), `asked` (no_implicit_overrider), default_invokes' ScratchFrame with
std::ranges::contains (constant-expression.cpp, quadratic in classes). Each is the same recursion "bases, then members' element
classes, skip a class seen" with one predicate. The exponential walks are gone (good); a `for_each_subobject_class(c, seen, fn)` or,
better, recording the answer per class at completion would replace most. Confidence: CONFIRMED.

### CORRECTNESS (tripped over; not hunted)

**SB-16 (low, SUSPECTED) extension_error fails a trapped substitution whatever the diagnostic's mapping**
c7d191163e. context/diagnostics.cpp:118-131: under a Trap `extension_error` returns Failed before asking the severity, so
`-Wno-invalid-specialization` (or the pragma libc++ uses) makes the specialization valid outside a trap and a substitution failure
inside one. Settle: a specialization of a `[[clang::no_specializations]]` template named inside a requires-expression under the pragma.

(None confirmed beyond what later commits of the day already fixed: 79f101bd7e's exponential friend_of_derived fixed by 44c98807a2;
f35f328bda's uninitialized InstantiatedBase by 2700bcdac2/b796d965fe; fdf002f2af's defer_access change by 4edb61fff7.)

## Commit log
- 1ef7c4e891 ok (read in full)
- 111188d14a ok (read in full)
- ce480508d3 ok (read in full)
- a22be1c697 ok (read in full); SB-15
- a46fa2ffd8 SB-10, SB-15 (added lines read; removed side skimmed)
- 8708861417 ok (added lines read)
- c7d191163e SB-16 (added lines read)
- 5763f67e45 ok (format only; not read)
- eb6b6a576f ok (added lines read)
- 6ea92ff7f9 only skimmed (message)
- 1941045817 ok; SB-6 (header and numstat read: callers -183/+104, the new owner +136; bodies skimmed)
- 0aead4bbf1 ok (read in full)
- f3cc8d630a SB-6, SB-8 (read in full, both sides compared)
- 1700f8214f ok (comments only)
- bca24e7062 SB-9 (added lines read)
- 41782fbd40 ok; SB-15 (added lines read)
- 2925a6c1ea ok (added lines read)
- c0b73dc878 ok (added lines read)
- f2c13ea8ba ok; SB-15 (added lines read)
- 755ad9e7d9 ok (added lines read)
- 4272ee475b ok (added lines read); its one-overload bug fixed later by 5070cef8fa
- fdf002f2af SB-3, SB-7 (context, access, template-declaration, simple-declaration, mangling parts read in full; the 30 other files' one-line Restore/Deeper changes skimmed); behaviour change fixed later by 4edb61fff7
- 3dbcd2e543 SB-1 (added lines read)
- 04b529dc6e SB-13 (first 260 added lines read, vectors.cpp rest skimmed)
- 908e58fcde SB-13 (added lines read)
- 5d195a80f9 SB-9 (added lines read)
- 4edb61fff7 SB-7 (read in full)
- 1af1811998 ok (added lines read)
- 5070cef8fa ok (read in full)
- 3daad05d1c ok (added lines read)
- 1e03fa3211 SB-14 (sema2 part: added lines read; C front end and sema1 mangler parts not read: outside this track)
- f776418eef ok (added lines read)
- f7abc5de43 SB-9 (added lines read)
- 0ea1aa5243 SB-8 (statement comparison by script, header read)
- e0bbf0ed5e SB-8 (statement comparison by script: pure move confirmed)
- 648efd4bf3 SB-8 (class header read, body skimmed)
- 3dc41b4d26 SB-14; SB-1(d) (current code of find_derived_tags read in full; diff skimmed)
- 822bbc810c ok (added lines read)
- 5274d72f5e ok (added lines read)
- 7924040c00 ok (comment)
- 3184aacf95 SB-8 (signatures read, body skimmed)
- 9de423c6c5 SB-8 (signatures read, body skimmed)
- 619ffeb322 SB-8 (signatures and WrittenParameter read, body skimmed)
- e8d1523946 only skimmed
- 27a9cdbaf9 SB-1 (added lines read)
- 02b43ab657 ok (comment)
- 0e1c1122cd ok (added lines read)
- b33be28097 ok (added lines read)
- a25110c9a0 ok (added lines read)
- 9d91db5972 not read (2 lines)
- 4ac54264e4 ok (added lines read)
- 29bc6b6c22 SB-9 (added lines read)
- 51b0697181 ok (added lines read)
- 2d056332dd SB-8 (statement comparison by script: pure move confirmed)
- f35f328bda SB-8 (statement comparison by script: pure move; uninitialized members fixed later by 2700bcdac2)
- cb9d84aae5 ok (added lines read)
- 2700bcdac2 ok (fix of f35f328bda)
- b796d965fe SB-8 (signatures read, body skimmed)
- 86e53c1551 only skimmed
- 1525b528a9 SB-1, SB-5 (added lines read)
- 9125b076c0 SB-9 (read in full)
- d2fa94ed22 ok (added lines read)
- ac52d5e5da ok (added lines read)
- 34ccfbe630 ok (added lines read)
- 8f7d443a6a ok (added lines read)
- dfa53fb441 SB-12 (added lines read)
- 79f101bd7e ok (added lines read); exponential friend_of_derived fixed later by 44c98807a2
- e048879f59 SB-13 (first 70 added lines read, rest skimmed)
- ad1db15a0e SB-12 (added lines read)
- eb219715a2 SB-8 (signatures read, bodies skimmed)
- 44c98807a2 ok (driver and diagnostics parts read in full: one sink, no stderr writes left in Diagnostics)
- daf352034a ok (added lines read)
- 440b50d1e4 only skimmed (first 70 added lines)
- 86ced72a49 only skimmed (first 80 added lines)
- 3222db67a7 SB-11 (context and declarator parts read, mangler part skimmed)
- dfc81ec264 SB-1 (closure, lowering and static-storage parts read; mangling parts skimmed)
- 87eda9885c SB-2 (current code read in full, diff not read line by line)
- c0ab709c06 only skimmed
- b056715a41 only skimmed
- 30d043ac52 not read
- b61cabd33e only skimmed
- c987918e0e SB-2, SB-4 (lower/bit-field-units.cpp and its users read in full in the current tree)
- 37b065895b only skimmed
- 5b6f3dab38 SB-1, SB-5 (current code read in full)
- a3e8079799 only skimmed
- 3d9dc7d67d SB-1 (closures.cpp, closure-type.cpp, compile.cpp parts read; rest skimmed)
- 43f892978f ok (read in full)
- a20b4c6c35 SB-7 (ConceptScope read; rest skimmed)
