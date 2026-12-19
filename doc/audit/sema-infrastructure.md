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
| `semantic-tree.cpp` | node creation and the tree's index stability (32 `semantics[` uses) | `semantics[node].at` in the node factories reads the position of an operand the factory just checked; the tree owns its growth, so a view must be reacquired after any creation. |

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
| ADL output | `basic/name-lookup.cpp` (~L1356, *not re-traced*) | L | output collection, optional template output, held declaration | three outputs classified separately; algorithm untouched | B5/O-series | `cxx-sema` |
| Type interning | `Types::intern` | C | `TypeIndex`, `QualifiedType` | callers reading `type_table[t]` fields (1748) get a projection per field family | TY1-TY2 | `cxx-sema` layouts/types |
| Semantic nodes | `semantic-tree.cpp`, `expression/*` (472 uses) | R, C | `node.as<Kind::X>()` views | checked optional child projections (I11) | I11, P1 | `cxx-run` |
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

### Untyped output parameters

Not inventoried yet.  A mutable reference alone is not evidence; the I2 PR
inspects one real signature (below) and this section grows from that, one
sampled signature at a time.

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

Not yet run: imported name, explicit qualification bypassing a hidden name,
inaccessible re-export, two bases introducing an enumerator.  Check against
`doc/audit/dcl.enum/` and `src/test/cxx/sema` when I2/I3 start.

## Status

I1 is this document.  I2 (one fallible type-name lookup) and I3 (one binding
read and writer) are not started; the families above that were not re-traced
are the next reading, not findings.
