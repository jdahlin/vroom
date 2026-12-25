# sema2 rules (declaration/ class/ template/ basic/ exception/ module/) — review notes

(work in progress: findings are appended as they are confirmed)

## Coverage

Module: `src/frontend/cplusplus/sema2/rules/{declaration,class,template,basic,exception,module}`,
60,830 lines (declaration 19,057; class 11,613; template 26,019; basic 3,602; exception 307;
module 232).  Read by eye, nothing built or run.  Plans read: `doc/PLAN-sema2.md` (head, Layers,
"How the code reads", Measurements, "One authority"), `doc/PLAN-sema2-declarations.md`,
`doc/STYLE-sema.md`; `doc/PLAN-sema2-migration.md` only by its headings.

- Read in full (4,650 lines): `template/instantiation.cpp` (3,328), `template/instance-bindings.cpp`
  (293), `basic/name-lookup.cpp` (400) and `.h`, `class/member-lookup.cpp` (233).
- Read in part (functions named in the findings, plus outlines of every function):
  `template/templates.h` (class and field outline), `template/argument-deduction.cpp`
  (`deduced_specialization`, `function_specialization`, outline), `template/substitution.cpp`
  (`expression`, `place`, `variable_bound`), `template/type-substitution.cpp` (`type`, first 150
  lines), `template/constraints.cpp` (two functions), `template/template-declaration.cpp` (four
  places), `template/friend-template.cpp`, `template/unexpanded-packs.h`,
  `template/template-arguments.cpp` (one place), `class/class-specifier.cpp` (`class_body`,
  `elaborated_class`, `member_function`: ~560 of 2,973), `class/access.cpp` (first 165 lines),
  `declaration/declarations.h` (the state at the end, the plan's subject),
  `declaration/simple-declaration.cpp` (outline, `first_declared_function`),
  `declaration/decl-specifier.cpp` (Table 14), `declaration/declarator.cpp` (one place),
  `declaration/x86-header-functions.h`, `basic/linkage.cpp` (two functions),
  `exception/try-block.cpp` and `module/export-declaration.cpp` (heads only).
- Outside the module, read because the rules' cost or safety depends on it: `context/context.cpp`
  (`hide`, `hidden_friend`, `found_together`, `drop_parameters`, `written_parameter`),
  `storage/specialization-keys.cpp` (all), `model/template.h` (`Specialization`),
  `src/include/frontend/cplusplus/owned.h` (`OwnedArray`, `Scratch`, `ScratchFrame`).
- Not read (grep only: includes, `.inc`, `thread_local`, `?:`, std containers, spelling compares,
  scans of `context.*` lists, `context.errors()`, `drop_parameters`, `Restore`): everything else,
  among it all of `declaration/attributes.cpp`, `enum-specifier.cpp`, `structured-binding.cpp`,
  `placeholder-deduction.cpp`, `coroutine-definition.cpp`, `function-definition.cpp`;
  `class/friends.cpp`, `implicit-members.cpp`, `special-members.cpp`, `defaulted-comparison.cpp`,
  `virtual-functions.cpp`, `member-using.cpp`; `template/statement-substitution.cpp`,
  `dependent-substitution.cpp`, `pack-expansion.cpp`, `partial-specialization.cpp`,
  `explicit-specialization.cpp`, `class-deduction.cpp`, `alias-deduction.cpp`,
  `variable-template.cpp`, `constraint-order.cpp`; `basic/qualified-lookup.cpp`,
  `argument-dependent-lookup.cpp`, `allocation-functions.cpp`, `function-name.cpp`.
  No file was compared line by line with its sema1 counterpart (`sema/` has its own reviewer).

## State of the module

The rules are in better shape than their size suggests on the points the brief asked about.  No
file includes or calls sema1 (comments in 13 files say "ported from", none includes it); there is
no `.inc`, no `thread_local`, no global, no allocating std container and no `?:` in these six
directories; handles are typed everywhere (no `EntityIndex`, no integer made into an index), and the
classic dangling-reference hazards are designed out below the rules: a specialization's arguments
are read by position (`model/template.h:288`), a scratch frame's span stays readable after the
stack grows (`owned.h:634`), work lists are read by index and copied (`instantiation.cpp:347`).
Instantiation depth is bounded and stack-guarded at its entries.  What is wrong is of three kinds.
(1) State: `DeclarationRules` (KNOWN, growing) and `Substitution` carry many mode flags that callers
set and restore by hand, and a handful of parameters and results travel through `Context` fields.
(2) Cost: the specialization cache itself is a proper hash table, but around it the rules keep
translation-unit-wide lists that are searched linearly, one of them (the hidden declarations of a
namespace) on a path that makes class instantiation quadratic; and temporaries are heap arrays
where a scratch frame would do.  (3) Sequences written two or three times that have already
drifted (the instantiation life cycle, what completes a class, a member function's substituted
declaration).  The two files that matter most are `template/instantiation.cpp` and
`template/templates.h`.

## DUPLICATION

### [medium] [CONFIRMED] The instantiation life cycle (Defining → Defined/Diagnosed/Unsupported) is written out six times
`src/frontend/cplusplus/sema2/rules/template/instantiation.cpp:105-119` (function), `:616-629`
(enumeration), `:663-671` (variable), `:1337-1347` (local class), `:1422-1431` (local member
function), `:1746-1764` (class), `:2436-2454` (default member initializer).  Each sets
`Instantiation::Defining` through `Specializations`, runs the work, then maps
`Failure::Diagnosed`→`Diagnosed`, any other failure→`Unsupported`, success→`Defined`.  The copies
have already drifted: the function's also knows "defined later → NotBegun" (`:117`), the class's
sets `Defining`, resets to `NotBegun`, then `Diagnosed`/`Defining` again by hand (`:1701-1710`,
`:1746`) and on a non-diagnosed failure of partial-specialization matching leaves `NotBegun` so the
failing match is repeated on every later `complete()` (`:1716`).  Smallest fix: one guard object
(`Specializations::Defining scope(entity)`, with `finish(Checked)`), which also removes the
hand-written state restore.

### [medium] [CONFIRMED] "What completes a class" is written once for a class-specifier and once for an instantiation
`class/class-specifier.cpp:673-724` (`class_body`) and `template/instantiation.cpp:2369-2387`
(`instantiate_class`) run the same closing sequence by hand: `inherit_constructors`,
`close_layout`, `ClassCompletion::complete`, `AllocationRules::completed_class_deallocation`,
`completed_overriders`, `strict_enough`, the exception-specification check, `ComparisonRules::define`.
They already differ: the written class also runs `declare_equality`, `members_named_as_class`,
`one_variant_initializer`, `constexpr_defaulted` and `overriders_no_laxer`; the instantiated one
runs `exceptions_no_laxer` and `keep_default_initializers`; the order of `inherit_constructors` and
`close_layout` is swapped.  Whether each difference is intended cannot be told from the code.
`ClassCompletion` (`class/class-completion.h`, 33 lines) is the named owner and holds one step of
the eight.  Smallest fix: move the shared steps into `ClassCompletion::complete(Class)` and leave
only the genuinely different ones at the two callers.

### [medium] [CONFIRMED] A member function's declaration is substituted by three near copies
`instantiation.cpp:2748-2821` (`instantiate_member_function`), `:2916-2959` (the function half of
`instantiate_member_template`), `:1829-1903` (friend functions in `instantiate_friends`): each
substitutes the declared return type, then the parameters, reports "X's type invalid with the
template's arguments", checks `returnable`, evaluates `explicit_of`, declares the function and copies
static/constructor/deleted/explicit/inline marks from the pattern.  The member-template copy does
not check `not_declared_twice` before declaring, the friend copy has no `returnable` check: the
differences look accidental.  Smallest fix: one `substituted_signature(substitution, pattern, at,
what) -> Analysed<FunctionSignature>` (the struct exists, `templates.h:173`) and one
`copy_declared_properties(pattern, declared)`.

### [low] [CONFIRMED] "recursive template instantiation exceeded maximum depth" has two implementations
`instantiation.cpp:375-389` (`may_nest`: stack guard + depth + `Diagnostics::Reported`) and
`:859-863` (`instantiate_exception`, depth only, no stack guard, no `Reported`).  The second is a
copy that lost two of the three checks; call `may_nest` there.

### [low] [CONFIRMED] `DeferredAccessCheck` followed by assignments to `context.used_by`: 29 of them (12 `entity`, 17 `region`)
e.g. `instantiation.cpp:438-440`, `:2211-2213`.  The guard restores `used_by` but each caller fills
`entity` and `region` by hand after constructing it; a caller that forgets one inherits the
outer entity's access.  Fix: the guard's constructor takes the entity and region.

## ARCHITECTURE

### Largest files and functions

| Lines | File | | Lines | Function |
| --- | --- | --- | --- | --- |
| 3,328 | `template/instantiation.cpp` | | 384 | `Substitution::dependent` (`template/dependent-substitution.cpp:266`) |
| 2,973 | `class/class-specifier.cpp` | | 355 | `Substitution::statement` (`template/statement-substitution.cpp:246`) |
| 2,954 | `template/template-declaration.cpp` | | 277 | `Substitution::type` (`template/type-substitution.cpp:73`) |
| 2,463 | `declaration/simple-declaration.cpp` | | 212 | `attribute` (`declaration/attributes.cpp:1105`) |
| 2,449 | `declaration/declarator.cpp` | | 173 | `DeclarationRules::variable_template` (`template/variable-template.cpp:53`) |
| 1,997 | `template/argument-deduction.cpp` | | 172 | `Substitution::of_kind` (`template/substitution.cpp:802`) |
| 1,913 | `declaration/decl-specifier.cpp` | | 171 | `DeclarationRules::member_function_template_declared` (`template/template-declaration.cpp:517`) |
| 1,791 | `declaration/declarations.h` | | 171 | `DeclarationRules::composed_declarator` (`declaration/declarator.cpp:466`) |
| 1,618 | `declaration/attributes.cpp` | | 168 | `DeclarationRules::function_defined` (`declaration/function-definition.cpp:107`) |
| 1,426 | `template/templates.h` | | 164 | `DeclarationRules::member_using_declarator` (`class/member-using.cpp:103`) |
| 1,402 | `declaration/enum-specifier.cpp` | | 163 | `DeclarationRules::function_template_named` (`template/template-declaration.cpp:2665`) |
| 1,217 | `template/template-arguments.cpp` | | 161 | `DeclarationRules::member_function_definition` (`class/class-specifier.cpp:2223`) |
| 1,173 | `class/defaulted-comparison.cpp` | | 155 | `DeclarationRules::member_function` (`class/class-specifier.cpp:2416`) |

### [medium] [KNOWN] `DeclarationRules` is the god class the plan says it is, and still growing
`doc/PLAN-sema2-declarations.md` (D2-D7 not started).  One line of fact for it: the plan's own
status says `declarations.h` "has 1,436 again" on 2026-12-24; at this commit it has 1,791, and its
methods are defined in `declaration/`, `class/`, `template/` and `module/`.

### [medium] [CONFIRMED] `TemplateRules` and `Substitution` are the same shape and no plan names them
`template/templates.h:194-885` (`TemplateRules`, ~690 lines of declarations: deduction, partial
ordering, constraints, instantiation of every member kind, friends, default arguments, alignment
attributes) and `:887-1426` (`Substitution`, ~540).  `TemplateRules` has little state
(`called_at`, `needed_at`, `ordering`, `ordered`, `ignored_expansion`, `matching_partial`) but is
constructed afresh at most call sites (`TemplateRules(context).complete(...)`), so `needed_at`,
which decides whether "in instantiation of template class … requested here" is noted
(`instantiation.cpp:1711`, `:1753`, `:2261`, `:2357`), is set only for the callers that keep an
object and call the setter (`templates.h:425`).  PLAN-sema2-declarations.md's test ("which parts
should the inner one inherit?") applies here unchanged.  Smallest step: split instantiation
(`Instantiator`, owning `needed_at` and the life-cycle guard) from deduction/ordering.

### [medium] [CONFIRMED] Success inferred from the diagnostic count, which STYLE-sema.md forbids
`doc/STYLE-sema.md` ("Never infer success by comparing diagnostic counts").  `context.errors()` is
compared before/after in 8 places of `template/instantiation.cpp` (`:280-283`, `:358-361`, `:1750-1753`,
`:2466-2485`), 8 of `template/constraints.cpp`, 7 of `template/argument-deduction.cpp`, 4 of
`template/template-declaration.cpp` (`:970-980`), 4 of `class/class-specifier.cpp`, 2 each in
`variable-template.cpp`, `template-arguments.cpp`, `explicit-specialization.cpp`,
`abbreviated-template.cpp`, `enum-specifier.cpp`, `declaration.cpp`.  Harm: an error reported inside a
`Diagnostics::Trap` or by an unrelated nested instantiation flips the decision ("in instantiation
of … requested here" notes attached to the wrong error; `explicit_of` at `:2485` turns a value
into `Failed{Diagnosed}` because *anything* under it reported).  Fix: the callee's `Checked`
already says Diagnosed; where a body "goes on after some errors" (`:282`) return that fact
(`Failures`), do not count.

### [medium] [CONFIRMED] A parameter passed through a context field: `context.explicitly_instantiated_at`
Set at `template/template-declaration.cpp:971`, cleared at `:973`; read and cleared by whichever
`instantiate_class` runs first (`instantiation.cpp:2309-2311`).  Between the two, `complete(c)`
matches partial specializations and checks constraints (`:1706`), which can instantiate *another*
class first; that one consumes the location and the explicitly instantiated class reports its
destructor errors at the pattern.  Fix: an argument of `complete`/`instantiate_class` (or a field
of the `TemplateRules` object, as `needed_at` already is).

### [low] [CONFIRMED] Names of library entities compared by spelling in the rules
- `template/constraints.cpp:212-219`: `is_assignable` and libstdc++'s `__details_is_assignable`
  (not a libstdc++ name I can find, but hard-coded as one) to word a diagnostic as clang does.
- `declaration/simple-declaration.cpp:1222-1229`: every function declared with C linkage is looked
  up by spelling in `x86_header_functions` (linear `std::array` scan in
  `declaration/x86-header-functions.h`) and compared with `"memcpy"`.  STYLE-sema.md says a name
  that means something is "recognized once, when it is declared … by an enumerator": this is that
  place, but the recognition is a string compare per declaration rather than interned `Name`s
  compared by identity (`Name` is an interned id; pre-intern the table once per `Context`).

### [low] [CONFIRMED] Sentinels and stale documentation
- `Name(0)` stands for "unnamed" in 43 places of these directories (e.g.
  `instantiation.cpp:1013`, `:2091`; `class-specifier.cpp:746`; `instance-bindings.cpp:80`) with no
  named query on `Name`; STYLE-sema.md keeps "sentinel encodings private to storage".
  `Context::UsedInstantiation::within` and `context.defining_use` are "1 more than the entry … (0:
  none)" (`context/context.h:694`, read at `instantiation.cpp:362-366`): an `Optional` index.
- `AGENTS.md` describes the C++ front end as `parser/` + `sema/` + `lower/` and does not mention
  `sema2/` at all, though it is where new analysis work goes (`doc/PLAN-sema2.md` status).
- `instantiation.cpp:1625-1627` and `argument-deduction.cpp:1848-1849` justify heap copies by a
  scratch behaviour `owned.h:634` no longer has (see PERF).

### [low] [CONFIRMED] File comment documents sema2 by reference to sema1
`instantiation.cpp:5` "Order (sema1's, sema/instantiation.cpp)".  The file it points to dies with
sema1; the order should be stated here on its own.

## OWNERSHIP

### [medium] [CONFIRMED] `Substitution` carries ~20 public mode flags that callers set and restore by hand
`template/templates.h:925-1065`: `keeps_alias`, `drops_alias`, `only_initializers`, `definition`,
`keeps_pack_counts`, `partial`, `mixed`, `empty_arrays`, `element`, `names_member`,
`diagnoses_access`, `names_class`, `subobject_type`, `keep_concepts`, `point`, `requirement_waits`,
`may_wait`, `rebuilds_requires`, `new_initializer`, `shared`.  Callers toggle them with
`Restore<bool>` (`instantiation.cpp:941`, `:1019`, `:2214-2215`, `:2251-2252`, `:2469`, `:2618`,
`:3002`, `:3094`) or without: `substitution.mixed = false` (`:2470`, `:2619`) and
`substitution.definition = pattern.defined_before()` (`:1128`) are plain assignments, and the
object is often shared: one `Substitution` serves every member of an instantiated class (`:2255`)
and every member of a local class (`:1357`, where `definition` set for one member's body stays for
the next member's default arguments).  `mixed` is an out-parameter in disguise: it is reset before
each use, so it only goes wrong when `member_template_type`/`explicit_of` nest (a substitution
under them that itself asks `partial`), but nothing prevents that.  Fix: return `mixed` in the result (`Substituted<T>` already has room for a reason);
make the per-call modes an options argument.

### [medium] [CONFIRMED] Results and parameters handed over through `Context` fields
Besides `explicitly_instantiated_at` (ARCHITECTURE): `context.pack_named` is set as a side effect
of any successful lookup (`basic/name-lookup.cpp:101-104`) and read by whoever asks next
(`declaration/declarator.cpp:437`, `decltype-specifier.cpp:73`, `template/unexpanded-packs.h:53`),
with `PackNames` (`unexpanded-packs.h:28-46`) saving and merging it by hand;
`context.alias_named` is `template_id_type`'s second result (`template/template-arguments.cpp:1181,
1184`), cleared and read back by `alias_template` (`template-declaration.cpp:238-244`);
`context.head_access` is set by one guard and cleared by another class's constructor
(`template-declaration.cpp:58,63`; `class/access.cpp:44-46`).  Each works only while nothing
between the write and the read performs the same operation; lookups and template-ids nest freely
(a default argument, a decltype operand).  Fix: return them (`LookupResult` can say it named a
pack; `template_id_type` can return the alias with the type).

### [low] [CONFIRMED] 51 hand-placed `context.drop_parameters` on error paths
`declaration/declarator.cpp` (13), `class/class-specifier.cpp` (11, all in `member_function`,
`:2422-2530`), `template/friend-template.cpp` (7), `class/friends.cpp` (6), … .  Every early return
between building a parameter run and declaring its function must remember it.  A forgotten one
only wastes records (`Context::drop_parameters`, `context/context.cpp:775`, truncates when the run
is last), so this is cost of change, not a bug: a guard that drops unless the run was handed to a
declaration would delete the 51 lines.

### [low] [CONFIRMED] Class instantiation state set, unset and set again by hand
`instantiation.cpp:1701-1710`: `Defining` during partial-specialization matching, back to
`NotBegun`, then `Diagnosed` or (later, `:1746`) `Defining` again.  An early `return` between
`:1701` and `:1708` cannot happen today, but nothing enforces it.  Covered by the guard proposed
under DUPLICATION.

## PERF

### [high] [CONFIRMED] A hidden friend instantiated with its class walks every hidden declaration of the namespace
`template/instantiation.cpp:1849-1853` (`instantiate_friends`) asks
`context.hidden_friend(function->scope(), name, parameters)` for each friend function a class
template's definition declares, once per instantiation of the class.
`Context::hidden_friend` (`context/context.cpp:951-972`) returns early only when the scope has no
hidden declaration of that *name*; otherwise it walks `storage.scopes[target].hidden`, the list of
*all* hidden declarations of the scope, comparing names.  That list also receives every class
template specialization (`class_specialization`, `instantiation.cpp:1655`: `declare_hidden_class(
of.scope(), …)`) and every function template specialization (`argument-deduction.cpp:1943`:
`declare_hidden_function(of.scope(), …)`) of the templates of that namespace.  So n = all
specializations made so far of templates in one namespace (`std::__1`, `v8::internal`: 10^4-10^5),
and the cost is n per instantiated class with a friend `operator==`/`swap`/`operator<<` once the
first such friend exists: quadratic in the size of the program.  The same walk is made for
every ordinary function first declared in a namespace or block when its name has any hidden
declaration there (`declaration/simple-declaration.cpp:1302-1303`,
`declaration/block-declaration.cpp:79`): an `operator==` or `swap` declared after specializations
of a template of that name exist.  `Context::hidden_template` (`context.cpp:974`) has the same
loop but no caller in `rules/` today.  Smallest fix: `storage.hidden_names` already maps (scope, name) to a
declaration; chain the hidden declarations of one name (`same_name`, as visible ones are) and walk
that chain; and do not put specializations, which "no lookup finds by name"
(`instantiation.cpp:1651`), on the list a by-name search walks.

### [medium] [CONFIRMED] Naming a function template specialization allocates before it looks in the cache
`template/argument-deduction.cpp:1848-1856` (`function_specialization`): the arguments are copied
into a heap `OwnedArray` first ("`arguments` may lie in a scratch frame, which the substitution
below moves"), then `published.find(of, kept)` is asked.  This runs for every deduced candidate of
every call, and nearly always hits the cache: one `malloc`/`free` per hit.  The stated reason no
longer holds: `Scratch::grow` keeps the outgrown block exactly "so that a frame's span() can still
be read" (`src/include/frontend/cplusplus/owned.h:634-646`), so a caller's span stays readable for
the life of its frame.  Same pattern, same stale reason: `instantiation.cpp:1628-1633`
(`class_specialization`, only when constrained), `:1702-1705` (`complete`).  Fix: `find` on the
caller's span first; drop the copies.

### [low] [CONFIRMED] Name lookup recomputes the using-directive closure and re-merges overload sets on every lookup
- `basic/name-lookup.cpp:124-125`: `unqualified` calls `nominations()` (the transitive closure of
  using-directives and inline namespaces, with `common_namespace`, a depth x depth walk per
  nominated namespace, `:23-30`) at every enclosing scope that has a directive or an inline
  namespace, for every lookup that reaches it.  The plan's table ("Lookup … the inline namespace
  relation is found by scanning … not measured", `doc/PLAN-sema2.md` "One authority") knows the
  inline half; the directive closure is the same shape.  KNOWN in part.
- `basic/name-lookup.cpp:212-221`, `:363-372`: a lookup in a namespace with an inline namespace
  (`std` with libc++'s `__1`: every `std::name`) goes through `collect` + `together`, and
  `Context::found_together` (`context/context.cpp:632-641`) appends all introductions but the first
  to the permanent table `storage.found_together`, once per lookup.  `std::swap`/`std::get`/
  `std::move` named k times with m overloads leaves k x (m-1) indexes that nothing frees (see
  MEMORY).
- `class/member-lookup.cpp:147-176`: `lookup_set` descends every non-virtual base again for each
  path and has no negative answer per class; every unqualified name used in a member function and
  not found in the class (most: globals, namespace functions, types) walks the whole base tree
  with a hash lookup per base, for each enclosing class scope.  n = base subobjects (small for
  most classes, tens for CRTP stacks and `std::tuple`-like recursion).

### [medium] [CONFIRMED] Every name in an instantiated body is looked up by a linear scan of the bindings
`template/instance-bindings.cpp:44-57` (`Substitution::renamed`): a backwards scan of
`bindings` (`OwnedArray<Binding>`, one entry per parameter, local variable, local class, enumerator
renamed so far).  `Substitution::declaration` (`:257-291`) calls it first for *every* declaration
the pattern names — locals, but also every global function, member and type — and
`instance_of` (`:93-107`) calls it again for the owner, once per enclosing class level.  Type
substitution loses its early exit as soon as one binding exists
(`type-substitution.cpp:74-75`: `instances.empty() && bindings.empty()`), so a non-dependent class
type in the body then goes through `member_specialization` + `instance_of` too.  n = locals of
the body (tens normally, hundreds in generated or macro-heavy functions, and a lambda's body adds
to its enclosing function's substitution); cost is references × locals per instantiation, for
every instantiation of that body.  Smallest fix: bind by a side index on the pattern (a dense
`DeclarationIndex → slot` map valid for one pattern function, or a small open-addressed table in
`Substitution`), and test "is `from` declared in the pattern's function scope" before scanning.

### [medium] [CONFIRMED] Every use of a defaulted function allocates and scans a list that never shrinks
`instantiation.cpp:186-194` calls `use_compared` for each evaluated use of *any* defaulted
function (constructors, assignment operators and destructors included, not only comparisons).
`use_compared` (`:233-258`) builds an `OwnedArray<DeclarationIndex>` (heap: `owned.h` has no inline
storage, first `append` is a `malloc`) and walks all of `context.comparison_uses`, whose entries
are marked `taken` but never removed.  n = uses recorded while any defaulted comparison was being
defined, in the whole translation unit; cost = (uses of defaulted functions) × n.  Fix: return at
once unless `ComparisonRules::is_comparison(used.name())` (or the function has recorded uses: keep
the uses as a per-comparison list headed in its record), and drop taken entries.

### [medium] [SUSPECTED] Enclosing a local class scans every block-scope type of the translation unit
`instantiation.cpp:1257-1264` (`enclose_local`): `for (… : context.block_types())` over
`Context::local_types` (appended for every class and enumeration declared in a block,
`context/context.cpp:1012,1739,1758`, never trimmed), filtered by `other.scope().function() ==
function`.  `enclose(Class)` runs for each body, default argument and default member initializer
instantiated for a local class or closure of an instantiation (`:1449-1450`).  n = block-scope
types of the TU (lambdas included if closures are declared through `declare_class`: that settles
whether this is hundreds or tens of thousands on V8).  Fix: the function scope already lists its
block's declarations; walk the instantiated function's own scopes, or keep the types per function.

### [low] [CONFIRMED] Per-member scans in class instantiation
- `instantiation.cpp:2253`, `:2142-2154`: `instantiate_using_enums` is called once per member of
  every instantiated class and scans the TU-wide `context.member_enumerator_usings`, filtering by
  owner and by source position.  Free while no class has a member `using enum`; with U of them it
  is (all instantiated members) × U.  Keep them per class, or skip when the pattern has none.
- `:2067-2069`: `instantiate_unnamed_bit_fields` recounts the instance's unnamed bit-fields for
  every data member (members × unnamed bit-fields).
- `:583-600` `class_scope_specialization`: for a member template's specialization, a scan of all
  `context.kept_specializations`, constructing a `Substitution` and substituting the arguments for
  each candidate of the same template.
- `template/template-declaration.cpp:2742`, `template/friend-template.cpp:524`: each function
  template declaration scans `context.friend_templates` (all friend function templates of the TU).
- `basic/linkage.cpp:127`: each global-scope or C-linkage function declaration scans
  `context.namespaced_c`.

### [low] [CONFIRMED] Heap traffic per instantiation from `OwnedArray` temporaries
`OwnedArray` (`src/include/frontend/cplusplus/owned.h:261`) is `realloc`-backed with no inline
buffer.  Per class instantiation: `given` and `deduced` (`instantiation.cpp:1702-1705`), `bases`
(`:2324`), `of_specifier` per base (`:2208`), `types` per base (`:1945`), `written` friends
(`:1804`); per function body: `counts` (`:1130`), `initialized`, `substituted_values` (`:1147`);
plus each `Substitution` object's own `instances`/`outers`/`bindings` (`templates.h:1175-1229`),
and a `Substitution` is constructed for every default argument, exception specification and
definition.  `ScratchFrame` exists for exactly this; the comments at `:1146` and `:1625` explain
two cases that need stability, the rest do not.

## MEMORY

### [medium] [SUSPECTED] Substitution recurses per node with large frames and no stack guard of its own
`port::stack_guard_low()` is asked at instantiation entries (`instantiation.cpp:377`), in
constraints (`constraints.cpp:127,399`) and by the analysis of written expressions
(`rules/expression/expression.cpp:67`), but not by `Substitution::expression`/`place`
(`template/substitution.cpp:641-709`), `Substitution::statement` (355 lines in one function,
`statement-substitution.cpp:246`), `Substitution::dependent` (384 lines) or `Substitution::type`
(277 lines), which recurse once per nested node of the pattern.  A pattern the guarded analysis
accepted near its limit (a long `a + b + …` chain, an `else if` ladder) is walked again by
functions whose frames are not the analysis's; the comment at `substitution.cpp:677` shows frames
were already tuned by hand.  What would settle it: the frame sizes of these four against
`ExpressionRules`' entry, or a 100k-term fold in a template.  Fix: ask the guard in `place`,
`statement` and `type` and refuse as `may_nest` does.

### [low] [CONFIRMED] Work lists of the whole translation unit are never released or compacted
`context.used_instantiations` (24+ bytes per used function/variable, consumed by index in
`define_used`, `instantiation.cpp:343-372`), `comparison_uses`, `kept_specializations`,
`member_enumerator_usings`, `local_types`: all grow for the life of the `Context`.  Per-TU they
are bounded by the program; they matter only together with the PERF scans above.

### [low] [CONFIRMED] Lookups and failed deductions leave permanent records
- `storage.found_together` grows by one run per merged lookup result (`context/context.cpp:632`),
  never deduplicated: identical runs are appended again for each use of the same name.
- `template/argument-deduction.cpp:1943-1982`: the specialization's function is declared
  (`declare_hidden_function`: a declaration record, a function record, its parameter run, an entry
  on the scope's hidden list) before `operator_specialization` and the explicit-specifier can still
  fail the deduction; on failure the records stay, unpublished, and the next deduction with the
  same arguments makes them again.  Fix: run both checks on the substituted signature before
  declaring.

## BUGS

### [low] [SUSPECTED] `explicit_of` substitutes the condition twice when it is ill-formed
`instantiation.cpp:2472-2481`: first under a `Trap`, then again outside it to get the message.
Side effects of the first run (specializations declared, closures numbered, lambdas of the
condition) happen twice.  A program with a lambda in `explicit(...)` would settle it.
