# Sema handles for parameters of more than one kind (steps H1-H5, a proposal)

Goal: `EntityIndex` only inside a small core.  On branch
`cxx/sema-class-params` at 0095ea217, parameters whose function only ever
receives one of Function, Class, Field or Variable have that handle.  This
plan covers the rest.

## What is left

236 parameters of `SemanticAnalysis` member functions, with the entity kinds
each received over the local C++ suites (a run with a logging probe; a kind
no test exercises does not show):

| Kinds received (beside "none") | Parameters |
|---|---|
| none only (no entity, or `Entity::Kind::None`) | 18 |
| one | 113 |
| two | 34 |
| three | 23 |
| four or more | 48 |

Among the single-kind ones: TemplateEntity 30, ClassType or 0 16, Function or
0 9.  The common pairs: Function/Variable 8, StructuredBinding/Variable 5,
Field/Function 3.

## Design

The entity already carries its kind.  A handle therefore needs no tag of its
own: every handle is `sema::Node` (index-only, 4 bytes; commits `8c9ef1394`
and `404b061b7` removed the analysis pointer from handles and made index 0
the empty state for `Optional<handle>`, while `Scope` keeps index 0 for the
global namespace), and its type says which kinds it may hold.
See `doc/SEP-1.md` for removing the `const SemanticAnalysis &` argument from
read-only handle queries.

1. **Any entity: `sema::Declared`.**  The base class every handle already has
   (`name()`, `type()`, `enclosing()`, `access()`).  Parameters that receive
   four or more kinds take it; where 0 is possible, `Optional<sema::Declared>`.
2. **Templates: `sema::TemplateName : Declared`** for `Kind::TemplateEntity`,
   with `record()` giving the existing `sema::Template` (which wraps the
   template record, not the entity).
3. **Pairs: a named class per pair**, derived from `Declared`, built from
   either handle and read back with `function()`, `variable()`, ... returning
   `Optional`:

   ```cpp
   class FunctionOrVariable : public Declared
   {
     public:
       FunctionOrVariable(Function f);
       FunctionOrVariable(Variable v);
       Optional<Function> function() const;
       Optional<Variable> variable() const;
   };
   ```

4. **None is `Optional<handle>`**, never index 0.  Index 0 means the global
   namespace in some places, so a parameter that can be a scope takes
   `sema::Scope`, not an optional one (converting two files to
   `Optional<sema::Scope>` broke them for this reason).

### Why not `std::variant`

A `std::variant<Function, Variable>` would store a tag the entity already
has, take 24 bytes instead of 16, and need `std::visit` or `get_if` where a
method call reads better.  It remains the choice for a value that is not an
entity in one of its cases.

## Steps

| Step | What | Parameters | State |
|---|---|---|---|
| H1 | `declared_of()` and `sema::Declared` for four or more kinds | 48 | 29 done; those that may be none or are tested for none are left |
| H2 | `sema::TemplateName` | 30 | 28 done; two that test for none are left |
| H3 | Pair classes: Function/Variable, StructuredBinding/Variable, Field/Function | 16 | 14 done (sema/pair-type.h); two that test for none are left |
| H4 | `Optional<sema::Class>` and `Optional<sema::Function>` | 25 | 26 done; their bodies and callers still convert with index_of() and class_or_none() |
| H5 | What remains, read one by one (scopes, types' entities, `Kind::None`) | rest | |

H1 first: it is mechanical, and narrowing a `Declared` parameter to a pair or
a single kind later changes only its callers.

## Costs

- A body that reads `entity_table[e]` keeps working: a handle converts to
  `EntityIndex`.  So a step types the interface and not the body; bodies
  follow, using the handle's methods.
- `Optional<handle>` does not convert, so H4 adds `index_of()` in bodies until
  they are rewritten.
- A kind no test exercises fails the checked conversion where it used to run.
  `Declared` checks only that there is an entity, so H1 adds no such risk.

## Check

Each step: the local C++ suites (cxx-sema, diag, cxx-spec, cxx-unsupported,
cxx-mangle, cxx-mangle-unit, cxx-run at -O0 and -O2) and CI with gcc 14.

## H5 state (the tail, by what was received over the local suites)

139 parameters are probed and still EntityIndex.  Done: the three of an
enumerator (sema::Enumerator).  Left, each needing a decision:
- held entities (Kind::None, a refused declaration): 11 take
  sema::Declared; three test for none or reassign, left;
- block scope or none (6), class/namespace/block scope (4): need a scope
  handle that can be a block;
- function or none (7) and classes (7) that the converter excluded because
  their bodies test or reassign them: by hand;
- fields (5): sema::Field, excluded for the same reason;
- template argument kinds (dependent value, dependent written, template
  template parameter): need handles of their own;
- the rest take three or more kinds: stay sema::Declared candidates.
- mixed kinds, never "no entity": 59 more parameters take sema::Declared;
  13 whose bodies test for none or reassign are left.
- scopes: the parameters that name a scope (0 is the global namespace)
  take sema::Scope; those where 0 means none are left.
- held entity or some kind, never "no entity": sema::Declared.

## SEP-2 status (typed handles in sema/basic), 2026-12-18

On top of #1449 (8bcc680e3b), PR #1450.  Counts in `sema/basic`, before ->
after: name-lookup.cpp EntityIndex 82 -> 55, raw `for (EntityIndex` loops
17 -> 10; literal-types.cpp 4 -> 3; allocation-functions.cpp 5 -> 7 (the
helper's signature, held names stay raw); translation-unit.cpp 48 -> 48.

- B1 done: `implicit_default_constexpr` converts once; the implicit
  allocation function's duplicate search is `find_declared_overload`.  Not
  done: tests of a user declaration before and after the implicit one.
- B2 done: `lookup_in_namespace`, `declared_around`,
  `lookup_unqualified_chain` (`VisibleNamespace`, the directive-closure
  cache and `common_namespace` hold Scopes).  Tests:
  `namespace.qual-using-directive-search`, `basic.lookup-horizon-and-shadowing`.
- B3 done: `associated_with`, `associated_namespaces` and eight callers hold
  `OwnedArray<Class>` / `OwnedArray<Scope>`; `walked` stays raw until a
  work item's kind is checked.  Test: `basic.lookup-adl-associated-sets`.
- B4 audited, no change: every remaining `overloads_of` loop in sema/basic
  (`all_past_horizon`, `note_visibility`, the late-declaration scan, ADL's
  hidden-friend visibility) walks a chain that can hold a held template name
  or a non-function, so none has a head and links that are all functions.
- B1 test added: `basic.stc.dynamic-user-allocation-function` (a user
  operator new declared before the implicit one, defined after the first use).
- B5, what was typed: `linked_function` and the using-declaration conflict
  check iterate `sema::Function`; `multiversioned_functions` holds
  `Function`, `unit_local_touched` holds `Declared` (the memo's index keys
  and the outermost `UnitLocalQuery` reset are unchanged).  Left raw, with
  the reason: `block_declared` (friends and other non-functions share it),
  `unit_local_uncached`'s enclosing walk (calls the raw helpers
  `enclosing_function` and `visible_local_class`), the contiguous scan from
  `record.entity + 1` for unnamed member classes (kept as the SEP says),
  and `overloads_of` chains (mixed).  `declare`'s prior-declaration typing
  and `declare_in_block_with_linkage`/`declare_local` are not done.
- B6: syntax-audit has the check `vcc-entity-index-loop-over-typed-range`
  (scoped to sema/basic; 0 findings there, 38 in the rest of sema/, the
  follow-up) with a selftest fixture, `vtest --check syntax-audit --selftest`
  (the typed-range loop is reported, a mixed chain is not; the EntityIndex
  alias is matched).  Suites at the last code commit: cxx-sema 4954,
  diag 406, cxx-prefix 3089, cxx-run -O0 3073 / -O2 3085, cxx-spec 590,
  cxx-unsupported 19, cxx-mangle 15, cxx-mangle-unit 45, cplusplus-check
  clean; nothing blessed.  There is no "ambient isolation" test in this tree.
  Objects: 308 -O0/-O2 compiles of every 20th cxx/run test, byte-identical
  to #1449's (the 2 differing are one file both builds refuse without its
  per-test flags).  openttd.cpp -fsyntax-only (libc++, one pinned CPU, three
  alternating pairs): 12.936e9 instructions at #1449, 12.928e9 here
  (-0.06%), peak RSS 363 MB both, wall time within noise (0.97-1.98 s).

### SEP-2 B0: the raw range loops left in sema/basic, by what they yield

Counted after B1-B5 (`grep "for (EntityIndex"`): 19 of 28.  literal-types.cpp's three
loops over `bases()` and `members()` (typed ranges) became `Base` / `Field`.

| Loop | What it yields | Why it stays |
|---|---|---|
| allocation-functions:87, name-lookup:206, 491, 849, 1428, translation-unit:1182, 1296 | an overload chain from `overloads_of` | a held template name or a non-function can head or sit in the chain (`all_past_horizon` answers false for one); read-only |
| translation-unit:1137 | the chain by `next_overload` from `prior` | mixed; ends at the first matching function |
| name-lookup:449, 450, 618, 1810, translation-unit:231 | lexical / enclosing walks ending at the global scope | the step is `lexical_parent` or a raw helper (`enclosing_function`, `visible_local_class`), which take indices |
| name-lookup:1208 | `walked`, the classes whose bases were walked | raw until a work item's kind is checked (B3) |
| name-lookup:1384 | held function-template names ADL found | held names, not functions |
| translation-unit:517, 585, 1839 | `block_declared` | friends and other non-functions share it |
| translation-unit:973 | `ill_formed_member_classes` | compared with a record's raw entity |
| translation-unit:1036 | a contiguous scan from `record.entity + 1` | kept as the SEP says: members of an unnamed class follow it in the table |

Writes: `entity_table.set(..., next_overload, ...)` in allocation-functions
and `declare`, `bind` calls, and the `hidden_type` copies stay explicit table
mutations.

SEP-2 B5, `prior` in `declare` and `declare_local` (PR 1452): an
`Optional<sema::Declared>`.  Each assignment converts an unclassified lookup
result once (`declared_or_none`, or the typed Function/Declared a lookup
returns); raw keys that stay (table lookups, held-template chains, `hides`,
`using_tail`) take `index_of(prior)`.  Unchanged: `block_declared` and
`overloads_of` chains (mixed), the unnamed-class scan.  ASan (`vcc-asan`)
`cxx-sema` found and fixed: a null `qsort` in vtest's suite, a null COFF state
read in the section order, and a use-after-free in
`evaluate_analysed_expressions` (a lambda body's analysis moved the array it
iterated).  Left: two ASan-only stack overflows in the constant evaluator's
recursion (`CXX/expr/expr.const/p2-0x.cpp`, C++11 and C++2a), bounded
recursion being PLAN-robustness.  The "ambient isolation test" is SEP-1's
(`src/test/cxx/ambient-analysis-test.cpp` on `cxx/sep1-ambient-analysis`): it
runs when SEP-1 lands.
