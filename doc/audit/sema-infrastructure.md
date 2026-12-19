# Sema infrastructure inventory (I1)

Issue #1481, step I1 of [PLAN-sema-rules.md](../PLAN-sema-rules.md).
A reading aid, not a target: no count here is a threshold.

## Base and references

- Base: `d6e5d49ce1` (main, merge of #1478).  Counts below are for that tree.
- #1476 (typed handles instead of `EntityIndex`) is closed unmerged: reference
  only, nothing from it is assumed on main.
- #1478 (enum code reads as [dcl.enum] and [enum.udecl]) is merged, so its
  `LookupResult::bound_in`/`found_in` and `Enumeration` handles are on the base.
  Recheck overlap if main moves before I2/I3 land.

## Method

```sh
git grep -hoE 'entity_table\[|type_table\[|semantics\[|function_templates\[|VTRY[A-Z_]*\(' d6e5d49ce1 -- 'src/frontend/cplusplus/sema/*.cpp' | sort | uniq -c
```

141 `.cpp` files under `sema/`: 4115 `entity_table[`, 1748 `type_table[`,
780 `semantics[`, 407 `function_templates[`, 784 `VTRY(`, 341 `VTRY_SET(`,
77 `VTRY_VALUE(`.  These are literal text matches, comments included.  They
miss whitespace variants, aliases (`auto &e = ...`), implicit conversions
(`Node` to `EntityIndex`) and writes through references.  Drift from the
earlier counts (4160/1751/780/407, 791/341/79 at `4433115f84`) is
from the changes through #1478, including the new template/dependent-using-enum.cpp.

| Directory | entity_table[ | type_table[ | semantics[ | function_templates[ | VTRY* |
|---|--:|--:|--:|--:|--:|
| basic | 0 | 44 | 1 | 7 | 20 |
| class | 1015 | 217 | 49 | 9 | 188 |
| declaration | 770 | 241 | 101 | 17 | 267 |
| exception | 25 | 15 | 1 | 0 | 1 |
| expression | 805 | 609 | 472 | 42 | 339 |
| ext | 199 | 195 | 104 | 9 | 154 |
| intro | 0 | 0 | 0 | 0 | 0 |
| overload | 180 | 103 | 11 | 32 | 40 |
| statement | 18 | 26 | 24 | 2 | 22 |
| template | 912 | 281 | 15 | 274 | 164 |
| core files (`sema/*.cpp`) | 191 | 17 | 2 | 15 | 7 |

Core files: `entities.cpp`, `instantiation.cpp`, `semantic-analysis.cpp`,
`semantic-tree.cpp`, `types.cpp`.  Reproduce with the command above and a
directory in the pathspec.

## Owners: where a raw access is expected

A subscript inside its owner is not a migration target.  Exempt single
operations, never a whole file.

| File | Owns | One justified operation |
|---|---|---|
| `entities.cpp` | the binding table (`Entities::binding`, `bind`), table growth | `Entities::bind` probes `slots`, may grow `scopes_by_name`, and rewrites an existing binding in place.  Indexing and growth must stay with the table; callers must not hold a `Binding &` across it. |
| `types.cpp` | canonical type identity | `Types::intern` checks local and inherited slots before appending a new canonical record to local storage. |
| `semantic-tree.cpp` | node creation and the tree's index stability; two literal `semantics[` matches (L120, L391), matching the core total above | L391 (`expression_node(Kind::Conversion, m, semantics[m.node].at, ...)`) reads the position of the operand node being wrapped: the conversion node takes its source position and is created by the owner, so no caller needs the record.  L120 is a visibility check (`tokens.pp.hidden(tokens[semantics[node].at].location)`) of a node the caller passed: a candidate for a typed position query, not an owner operation. |

## Families

Roles: R read, W write, L lookup, C construction.  "Next" is the roadmap
step that would migrate it.  Witness = the existing test that must keep
passing (`cxx-sema`, `cxx-run`, `diag`). Each row is a sample. The counts above describe the full tree.

| Family | Owner / representative | Role | Typed API today | Missing contract | Next | Witness |
|---|---|---|---|---|---|---|
| Enum recovery | `declaration/enum-specifier.cpp` (~L161, *sample*): `as_enumeration(type_table[type].entity)` then `declaring(enumeration).abandon()` | R, W | `Type::entity`, `as_enumeration(EntityIndex/Declared/Optional)`, `Enumeration` | read the enumeration from a `QualifiedType` projection instead of `type_table[..].entity`; keep zero, unrelated, incomplete and completed types distinct | TY4, TY15a | `src/test/cxx/sema`, `doc/audit/dcl.enum/` |
| Using-declaration lookup | `basic/name-lookup.cpp` (horizon, ~L712-760, *sample*) | L | `LookupResult{entity, found_in, bound_in, past_horizon}` | the point of the using-declaration (`u.at`) versus the original declaration's `declaring_token` stays two values; a typed binding with provenance | I3, B1-B4 | `doc/audit/dcl.enum/`, `cxx-sema` |
| Binding table | `Entities::binding` / `bind` | R / W | `Optional<const Binding &>`, `bind(scope,name,e,by_using,access)` | use the existing `bind_using` writer and keep no borrowed `Binding &` across growth | I3 | `cxx-sema` |
| ADL output | `basic/name-lookup.cpp` `argument_dependent_lookup` (L1399; sampled below) | L | `OwnedArray<Function> &found`, `Optional<OwnedArray<Declared> &> templates`, `Optional<Optional<Declared> &> held_by`, `bool` result | three outputs and a bool carry one outcome; algorithm untouched | B5, O-series | `cxx-sema`, `cxx-run` (ADL calls) |
| Type interning | `Types::intern` | C | `TypeIndex`, `QualifiedType` | callers reading `type_table[t]` fields (1748) get a projection per field family | TY1-TY2 | `cxx-sema` layouts/types |
| Semantic nodes | `semantic-tree.cpp`, `expression/*` (472 `semantics[` in expression/) | R, C | `node.as<Kind::X>()` views | checked optional child projections (I11) | I11, P1 | `cxx-run` |
| Template records | `template/*` (274 uses) | R, W | handles on `FunctionTemplate` | I9/I10 | I9, I10 | `cxx-sema` |
| Class members | `class/*` (1015 textual matches) | R, W | `sema::Class`, properties | I7: `Node` to `EntityIndex` conversion | I7 | `cxx-run` |

### Shared patterns sampled on the I1 base

Paths below are relative to `src/frontend/cplusplus/sema/`. The last column
gives a case to preserve when migrating that operation. A named run test
is a starting point for the regression check, not a coverage claim.

| Step | Owner and observed operation | Contract to preserve | Witness |
|---|---|---|---|
| I7 → M1 | `class/constructor.cpp:3683`, `implicit_special_members` gets a typed destructor, then reads constraints and writes triviality through the table. | Keep the unsatisfied diagnostic before the implicit, defaulted, nonvirtual shortcut. Let the class writer update both destructor references together. | `class.dtor-prospective-constrained.cpp` |
| I8 → D5/J3 | `class/constructor.cpp:53`, `declares_special_member` recognizes four positional children alongside DeclaratorParts. | Expose the parenthesized id and parameters on the view. Leave constructor versus destructor classification to the caller. | `parenthesized-special-members.cpp` |
| I9 → R3 | `template/constraints.cpp:184`, `type_constraint_satisfied` computes a pack position from a template record offset. | A parameter range must distinguish one parameter, a trailing pack and an invalid leading pack. | A unary type constraint with a second defaulted or pack parameter |
| I10 → R6 | `template/deduction-guide.cpp:395`, `implicit_guide_member` sets implicit origin separately from explicitness. | An implicit guide may come from an explicit constructor. Preserve its unevaluated explicit condition separately. | Deduce from a constructor with explicit(bool) in direct and copy initialization |
| I11 → P1 | `expression/postfix-expression.cpp:4595`, `call_with` follows a comma node's right operand to recover the static function. | A checked function projection must retain defaults and evaluate the object expression once. | `over.match.viable-static-member-default-argument-via-object.cpp` |
| I12 → R3 | `template/constraints.cpp:332`, `requires_expression` marks parameter substitution before entering the unevaluated requirements. | Restore both depths. Roll back immediate failures only and short-circuit remaining requirements. | `requires-expression-parameters.cpp` |
| I13 → O4 | `overload/overload-resolution.cpp:1248`, `ranked_function` returns success with an optional no-viable output set. | Keep unknown viability distinct from an allowed empty result and a diagnosed failure. | A probe with no viable candidate versus a required call with the same candidates |
| I14 → K3 | `expression/constant-evaluation.cpp:1374`, `immediate_function_address` inspects a pointer's count, element tag and object index before reading its entity. | A checked object query must exclude null and element places before checking whether the function is immediate. | A pointer to an immediate function escaping constant evaluation versus a null pointer |

### Untyped output parameters (one sampled family)

`bool argument_dependent_lookup(name, arguments, OwnedArray<Function> &found,
Optional<Declared> known_declared, Optional<OwnedArray<Declared> &> templates,
Optional<Optional<Declared> &> held_by) const` ([basic.lookup.argdep]).  Read
in code at `name-lookup.cpp` L1399-1480; a mutable reference alone is not the
criterion: each output below is *written* by the function.

| Output | Written when | Callers and what they consume |
|---|---|---|
| `found` (in/out: callers may pre-fill it) | a function bound in an associated namespace or a friend, each once | `postfix-expression.cpp` L2597 (`set` pre-filled with the ordinary-lookup functions, then `overload_set`), L2659, L4058; `operator-candidates.cpp` L439; `iteration-statement.cpp` L205 (begin/end) |
| `templates` (optional) | a function template's held name, each once; absent means a template makes the lookup unknown (`return false`) | L4058 (`adl_templates`), `operator-candidates.cpp` (`held_names`, also read before the call as `known`), `iteration-statement.cpp` |
| `held_by` (optional) | the held declaration that made the answer unknown | `operator-candidates.cpp` L439 only, passed on to `last_unsupported_held_by` |
| result `bool` | `false` = unknown (a declaration analysis did not follow) | every caller turns `false` into `not_supported_because(.., "basic.lookup.argdep", ..)` |

Missing contract: one outcome type that says *found*, *found with templates* or
*unknown, optionally held by D*, so that a caller cannot read `found` after `false`.
Witness: `adl-templates-keep-the-function.cpp`.  Next: B5 and the
O-series; the algorithm stays as it is.  Two of the callers pre-fill the
outputs, so a return-by-value design must keep an in/out form for them.

In `collect_written_casts`, the dependent braced cast in
`decltype(N::A<T>{})` passes the qualified name to `qualified_type_name`.
The lookup returns one `Analysed<QualifiedType>`. Only a successful result
with a nonzero type is recorded, and the speculative unsupported diagnostics
are discarded. The `cxx-run` test `abi.mangle-qualified-braced-cast` checks
the emitted symbols for both a class template and its const alias. Dropping
cv at this call site removes the K from the alias case and fails the test.

## Enum recovery

`enum_specifier` in `declaration/enum-specifier.cpp` asks the rules to
analyze the syntax and publish a type. On failure it checks for a nonzero
enum type before recovering the declaration. Only a definition that did
not finish is abandoned. The original failure is propagated. A failed
unscoped definition may also leave names unknown in its enclosing scope.

## Imported names

For `enum class E { a };`, the original name belongs to E. A class that
imports it through `using enum E` gets its own binding. In
`declaration/using-declaration.cpp`, `introduce_using` calls
`Entities::bind_using` with the access at the import. The enumerator
retains its identity. For unscoped enums the enclosing scope also sees
the enumerator directly.

In `basic/name-lookup.cpp`, the qualified class path passes the entity's
enclosing scope to `found_also` and records the selected class binding in
`bound_in`. Use that binding for access. For lookup at an earlier point,
check the using site as well as the original declaration's token.
`bound_member_call` only needs the yes/no answer from
`Scope::bound_by_using` when deciding on a base conversion. The four
`class-specifier.cpp` callers that also read access retain their existing API.

## C++20 lookup checks in #1482

| Case | Expected outcome |
|---|---|
| `namespace N { enum E { a }; } using N::a; int f() { return a; }` | Accepted |
| `enum class E { a }; class B { using enum E; }; struct D : B { E f() { return E::a; } };` | Accepted by explicit qualification |
| `enum class E { a }; class B { using enum E; }; struct D : B { using B::a; };` | Inaccessible re-export diagnosed at the using-declarator |
| Two public bases import the same E::a | Accepted in both orders |
| Two public bases import different enumerators named a | Ambiguous in both orders. Before the fix, overload lookup unwrapped an absent declaration and exited with status 70. |

`cxx_using_enum_ambiguous_bases.cpp` checks declaration identity and the
two ambiguity diagnostics. `namespace.udecl-private-base-member-template.cpp`
passes before and after the binding refactor. Forcing the using query to
false separately demonstrated that the test exercises the conversion.
