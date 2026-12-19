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
git grep -hoE 'entity_table\[|type_table\[|semantics\[|function_templates\[|VTRY[A-Z_]*\(' HEAD -- 'src/frontend/cplusplus/sema/*.cpp' | sort | uniq -c
```

141 `.cpp` files under `sema/`: 4115 `entity_table[`, 1748 `type_table[`,
780 `semantics[`, 407 `function_templates[`, 784 `VTRY(`, 341 `VTRY_SET(`,
77 `VTRY_VALUE(`.  These are literal text matches, comments included.  They
miss whitespace variants, aliases (`auto &e = ...`), implicit conversions
(`Node` to `EntityIndex`) and writes through references.  Drift from the
numbers in the issue (4160/1751/780/407, 791/341/79 at `4433115f84`) is
#1478 and the typed-handle commits: fewer subscripts, same files.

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
| `types.cpp` | canonical type identity | `Types::intern` hashes, deduplicates and appends, and fills inherited records; a caller never writes a `Type`. |
| `semantic-tree.cpp` | node creation and the tree's index stability; two literal `semantics[` matches (L120, L391), matching the core total above | L391 (`expression_node(Kind::Conversion, m, semantics[m.node].at, ...)`) reads the position of the operand node being wrapped: the conversion node takes its source position and is created by the owner, so no caller needs the record.  L120 is a visibility check (`tokens.pp.hidden(tokens[semantics[node].at].location)`) of a node the caller passed: a candidate for a typed position query, not an owner operation. |

## Families

Roles: R read, W write, L lookup, C construction.  "Next" is the roadmap
step that would migrate it.  Witness = the existing test that must keep
passing (`cxx-sema`, `cxx-run`, `diag`).  Entries marked *sample* were read in
the code; the rest are from the roadmap's I7-I14 tables and were not
re-traced here.

| Family | Owner / representative | Role | Typed API today | Missing contract | Next | Witness |
|---|---|---|---|---|---|---|
| Enum recovery | `declaration/enum-specifier.cpp` (~L161, *sample*): `as_enumeration(type_table[type].entity)` then `declaring(enumeration).abandon()` | R, W | `Type::entity`, `as_enumeration(EntityIndex/Declared/Optional)`, `Enumeration` | read the enumeration from a `QualifiedType` projection instead of `type_table[..].entity`; keep zero, unrelated, incomplete and completed types distinct | I2/TY2, E1-E4 | `src/test/cxx/sema`, `doc/audit/dcl.enum/` |
| Using-declaration lookup | `basic/name-lookup.cpp` (horizon, ~L712-760, *sample*) | L | `LookupResult{entity, found_in, bound_in, past_horizon}` | the point of the using-declaration (`u.at`) versus the original declaration's `declaring_token` stays two values; a typed binding with provenance | I3, B1-B4 | `doc/audit/dcl.enum/`, `cxx-sema` |
| Binding table | `Entities::binding` / `bind` | R / W | `Optional<const Binding &>`, `bind(scope,name,e,by_using,access)` | scope-level writer named for what it declares; no borrowed `Binding &` across growth | I3 | `cxx-sema` |
| ADL output | `basic/name-lookup.cpp` `argument_dependent_lookup` (L1399; sampled below) | L | `OwnedArray<Function> &found`, `Optional<OwnedArray<Declared> &> templates`, `Optional<Optional<Declared> &> held_by`, `bool` result | three outputs and a bool carry one outcome; algorithm untouched | B5, O-series | `cxx-sema`, `cxx-run` (ADL calls) |
| Type interning | `Types::intern` | C | `TypeIndex`, `QualifiedType` | callers reading `type_table[t]` fields (1748) get a projection per field family | TY1-TY2 | `cxx-sema` layouts/types |
| Semantic nodes | `semantic-tree.cpp`, `expression/*` (472 `semantics[` in expression/) | R, C | `node.as<Kind::X>()` views | checked optional child projections (I11) | I11, P1 | `cxx-run` |
| Template records | `template/*` (274 uses) | R, W | handles on `FunctionTemplate` | I9/I10 | I9, I10 | `cxx-sema` |
| Class members | `class/*` (1015 entity reads) | R, W | `sema::Class`, properties | I7: `Node` to `EntityIndex` conversion | I7 | `cxx-run` |

### Shared patterns I7-I14 (by roadmap section; *not re-traced*)

| ID | Pattern | Existing evidence in the roadmap |
|---|---|---|
| I7 | handles that flow back to the table (`Node::operator EntityIndex`) | `initializer.cpp`, `constructor.cpp` examples |
| I8 | grammar rebuilt from offsets and tokens | `constructor.cpp` L45-68, `argument-deduction.cpp` |
| I9 | template metadata and parallel ranges | `constraints.cpp`, `argument-deduction.cpp` |
| I10 | flags that are alternatives | `FunctionTemplate::is_*`, guide flags in `sema.h` |
| I11 | semantic tree traversal | `postfix-expression.cpp`, `constant-evaluation.cpp` |
| I12 | temporary state and rollback | `constraints.cpp`; see `try_substitution` / `probe_substitution` |
| I13 | overload results and candidate state | `overload-resolution.cpp` |
| I14 | constant values and evaluator objects | `constant-evaluation.cpp` |

Line numbers in the roadmap are for `675ae08ab8`; relocate them before use.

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
*unknown, held by D*, so that a caller cannot read `found` after `false`.
Witness: the ADL calls in `src/test/cxx/run` and `cxx-sema`.  Next: B5 and the
O-series; the algorithm stays as it is.  Two of the callers pre-fill the
outputs, so a return-by-value design must keep an in/out form for them.

In `collect_written_casts`, the dependent braced cast in
`decltype(N::A<T>{})` passes the qualified name to `qualified_type_name`.
The lookup returns one `Analysed<QualifiedType>`. Only a successful result
with a nonzero type is recorded, and the speculative unsupported diagnostics
are discarded. The `cxx-run` test `abi.mangle-qualified-braced-cast` checks
the emitted symbols for both a class template and its const alias. Dropping
cv at this call site removes the K from the alias case and fails the test.

## Trace: enum recovery and a using-declaration (*sample, one path*)

| Layer | What happens | Where |
|---|---|---|
| syntax | `enum-specifier` and a using-declaration are parsed; the parser never includes `sema.h` | `parser/`, `cxx-layering` |
| binding | the enumerator name is bound in the enclosing scope ([basic.scope.enum]/1) with `Entities::bind`; a using-declaration binds with `by_using_declaration` and `using_access` ([namespace.udecl]/19) | `entities.cpp` |
| entity | the lookup returns `LookupResult{entity, found_in, bound_in}`; `found_in` is the using-declaration's scope, `bound_in` the class whose binding was selected | `sema.h` `LookupResult` |
| type | an enumeration's `Type` carries `entity`; recovery checks `Kind::Enumeration` then `as_enumeration` | `enum-specifier.cpp` |
| diagnostic | emitted by the caller after lookup, at the name's location; access is checked after lookup | callers |
| mutation | `abandon()` on a definition that gave up; `Entities::bind` | `enum-specifier.cpp`, `entities.cpp` |

The horizon check is the one place where two points matter: a name found
through a using-declaration is hidden by the using-declaration's token
(`u.at > lookup_horizon`), not by the original declaration's.

## Cases to exercise (I3), status on this base

Probed with `v++ -x c++ -std=c++20 -fsyntax-only`; no change made.

| Case | Input | Result |
|---|---|---|
| imported name | `namespace N { enum E { a }; } using N::a; int f() { return a; }` | accepted |
| qualification bypasses a hidden name | `namespace N { int x; } namespace M { int x; namespace In { int x; } using namespace N; } int g() { int x = 0; return x + ::M::x + M::In::x; }` | accepted |
| inaccessible re-export | `struct B { enum E { e }; }; struct D : B { private: using B::e; }; int h() { return D::e; }` | rejected, [class.access] |
| two bases, different enumerators, same spelling | `struct A { enum E { a }; }; struct C { enum F { a }; }; struct D : A, C {}; int k() { return D::a; }` | rejected, ambiguous ([class.member.lookup]) |
| two bases, the same enumerator | `struct E0 { enum E { a }; }; struct B1 : E0 {}; struct B2 : E0 {}; struct D : B1, B2 {}; int k() { return D::a; }`; also two public bases and two virtual bases of one `S` | accepted (an enumerator is not a subobject-ambiguous member), matches the standard and clang |

No pre-existing difference found.  The private-base member template
call has a dedicated regression test (`namespace.udecl-private-base-member-template.cpp`).

## Status

I1 is this document.  I2 and I3 are in the same PR (#1482; #1483 and #1484
were closed as superseded).  #1481 stays open: not re-traced are the I7-I14
families and the other untyped output parameters (ADL is the one sampled),
and four `bound_by_using_access` callers in `class-specifier.cpp` remain
for I3.  The mutation of I3's test (forcing `by_using` false) shows the test
reaches the path; it is not a base/head comparison.
