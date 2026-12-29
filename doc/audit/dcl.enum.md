# Conformance audit: [dcl.enum] and [enum.udecl] (C++20, n4861)

**The verdicts come from the standard and hold; the results are those of the first
analysis (deleted 2026-12-25; its directory was called `sema/` too), measured 2026-11-30 to 2026-12-19.**  The probes are in
`doc/audit/dcl.enum/`; nobody has run them against today's `sema/`.

Date: 2026-11-30.  vcc at origin/main; reference compiler clang 23.

## Method

The verdicts come from the standard, not from a compiler.  For each
paragraph of `docs/cxx-spec/dcl/dcl.enum.md` and `enum.udecl.md`:

1. **Citations**: `[dcl.enum]/N` and `[enum.udecl]/N` in `src/`.
2. **Probes**: the paragraph's own examples, plus one small file for each
   "shall", "ill-formed" and rule about types, in `dcl.enum/`.  The
   prefix is the verdict the paragraph gives: `ok_` (well-formed) or
   `bad_` (ill-formed).  `dr2621_` depends on a later defect report.
3. Each probe is run through `v++ -x c++ -std=c++20 -fsyntax-only` and
   `clang++ -std=c++20 -fsyntax-only`.  A vcc rejection counts as
   **diagnosed** only when its message states the rule.  An error that
   says "the rules of [X] are not implemented yet" is a **refusal**: it
   only happens to give the right verdict.

## Result

47 probes: 20 `ok_`, 26 `bad_`, 1 depending on a DR.

| | vcc | clang |
|---|---:|---:|
| `ok_` accepted | 17 / 20 | 20 / 20 |
| `bad_` rejected | 24 / 26 | 24 / 26 |
| ... of those, diagnosed (not a refusal) | 15 / 24 | 24 / 24 |
| matches the standard, diagnosed | **32 / 46** | **44 / 46** |

### After the [dcl.enum]/4 and [enum.udecl]/1 fixes

`enumeration_previously_declared` (declaration/enum-specifier.cpp)
implements [dcl.enum]/4 clause by clause, and class_template_definition
checks [enum.udecl]/1 at the template's definition.  No probe now gets a
wrong verdict; **39 / 46** are diagnosed for the rule they test, and 7 are
still refusals (/5 non-constant, /5 and /7 no type holds the values, /11
unqualified lookup twice, enum.udecl/1 incomplete, /4 conflict).  The
`using enum` probes in class scope and with a nested-name-specifier pass
on main since this audit started.

## Per paragraph (before the fixes)

| para | rule | cited | probes | vcc |
|---|---|---:|---|---|
| dcl.enum/1 | grammar, redeclaration in class, qualified opaque decl only as explicit specialization | 7 | 4 | ok |
| /2 | scoped needs a name, enumerator values | 11 | 3 | ok |
| /3 | opaque redeclarations: same key and base, unscoped needs a base | 5 | 4 | ok |
| /4 | qualified enum-head-name: no decltype, previously declared in that scope (or inline namespace set) | **0** | 4 | **2 of 4**: inline namespace refused, wrong scope accepted, not-declared refused |
| /5 | enumerator types, integral constant, overflow | 13 | 6 | 4 diagnosed, 2 refused (non-constant initializer, no type holds the value) |
| /6 | complete after enum-base or `}` | 3 | 2 | ok |
| /7 | unfixed underlying type, no type fits | 2 | 3 | 1 refused (no type fits) |
| /8 | range of values, bit-field width | 9 | 2 | ok |
| /9 | layout-compatible enumerations | **0** | 1 | ok (through `__is_layout_compatible`) |
| /10 | integral promotion, no conversion to/from a scoped enum | 3 | 5 | ok |
| /11 | scopes of names, class member access | 2 | 6 | 3 refused: not-in-scope names hit "[basic.lookup.unqual] not implemented" and a class-scope enum name "kept as tokens" |
| enum.udecl/1 | not dependent, reachable enum-specifier | 4 | 3 | dependent type accepted; incomplete enum refused |
| /2 | enumerators as by using-declarations | 3 | 2 | block scope ok; namespace-qualified `using enum N::E` refused ([dcl.type.elab]) |
| /3 (note) | in class scope: members, found by member lookup | **0** | 1 | **refused** in class scope (class-specifier.cpp:1711) |
| /4 (note) | two using enums with one name conflict | **0** | 1 | refused |

## Bugs (wrong verdict, no refusal)

1. `bad_p4_wrong_scope`: `namespace B { enum A::E : int {}; }` is
   accepted.  [dcl.enum]/4 requires the declaration to be in a scope
   enclosing `A`; `B` doesn't enclose it.
2. `bad_udecl1_dependent`: `template<class T> struct S { using enum
   T::E; };` is accepted.  [enum.udecl]/1: the elaborated-enum-specifier
   shall not name a dependent type.

## Gaps (refused: right verdict by accident, or a valid program refused)

- [dcl.enum]/4: a qualified enum-head-name found through an inline
  namespace (`ok_p4_inline_ns`, enum-specifier.cpp:599) and one that finds
  nothing (`bad_p4_not_previously`) are both refused.
- [enum.udecl] in class scope, the standard's Example 1 (`ok_udecl3_ex1`).
- `using enum N::E` with a nested-name-specifier (`ok_udecl_namespace`,
  enum-specifier.cpp:1034).
- The conflict rule of [enum.udecl]/4 and the incomplete-enum rule of /1.
- [dcl.enum]/5 and /7, "no integer type holds the value": vcc refuses.
  **clang accepts** both with `-Wenum-too-large`, a clang extension, so
  here vcc should not copy clang: the standard says ill-formed.
- [dcl.enum]/11: the unqualified lookup failures behind Examples 4 and 5
  are refusals, not "not declared in this scope".

## Clang deviations found

- `enum U::E : int {}` where `U::E` comes from `using G::E;`: clang 23
  accepts it, and sema as clang; /4 excludes an enumeration "introduced by
  a using-declaration".
- clang's own SemaCXX/inline-namespace-redeclarations.cpp:32-34
  (`enum class alias::E { test = value }`, `value` looked up from the
  enumeration's semantic parent, an inline namespace) fails under clang 23
  ("reference to 'value' is ambiguous"); vcc now gives the test's and the
  standard's answer, 1.

- `bad_p5_no_type`, `bad_p7_no_type`: clang accepts an enumeration whose
  values no integral type holds (warning only).  A clang-derived test
  suite would mark these well-formed.

## Not covered by these probes

Opaque enum declarations as explicit specializations of a member
enumeration of a class template ([temp.expl.spec]), linkage of unnamed
enumerations across TUs ([basic.link], /11), enumerations in templates
(dependent bases, instantiation), attributes appertaining to enumerators
and to the enumeration (the probes only parse them).

## Reproducing

```
for f in doc/audit/dcl.enum/*.cpp; do build/linux/src/v++ -x c++ -std=c++20 -fsyntax-only $f; done
```

## Four compilers on the disputed cases (2026-11-30)

clang 23.1.6, g++-15 15.2.0, MSVC 19.52 (`/std:c++20 /permissive- /Zs`,
the msvc skill), vcc after the fixes.  "C++23" is P1787R6's lookup, which
clang trunk's own test expects.

| case | standard | vcc | clang 23 | GCC 15 | MSVC 19.52 |
|---|---|---|---|---|---|
| `enum class qualified::E { test = value }`, E declared in inline namespace `v1` | C++23: `v1::value`, 1 (n4861 /12 literally: scopes containing the enum-specifier) | 1 | ambiguous | ambiguous | 1 |
| `namespace ns` reopened inside inline `v1`, `value` used (inline-namespace-redeclarations.cpp:14) | 1 | 1 | ambiguous | 1 | ambiguous |
| `enum class a::E {}` through `namespace a = q` | well-formed | ok | ok | crash (UPSTREAM-BUGS.md G1) | ok |
| `enum U::E : int {}` after `using G::E` | ill-formed, [dcl.enum]/4 | rejects | accepts | rejects | rejects |

vcc agrees with the standard on all four; each other compiler differs on at
least one.

## Status at PR #1478 (2026-12-19): every paragraph accounted for

Rows were written from the code and the tests as they are; "spec" is the
`cxx-spec` suite (the standard's own examples, `src/test/cxx/spec/n4861`),
"sema" the `cxx-sema` suite (clang's own SemaCXX/CXX tests against clang's
recorded verdicts).  Files are under `src/frontend/cplusplus/sema/` of commit `289b103f21`.

| paragraph | basis | status | where | tests |
|---|---|---|---|---|
| dcl.enum/1 grammar, enum-name in its scope | standard | implemented | `declaration/enum-specifier.cpp` (`enum_specifier_rules`, `enum_head`, `declare_enumeration`) | spec, sema, `cxx/run/enum.udecl-*` |
| /2 scoped and unscoped, enumerator values, attributes | standard; refused: an attribute that has an effect | implemented; an attribute that has an effect is refused with a reason | `enum_head`, `enumerator_syntax`, `EnumerationDefinition::next_value` / `converted_value` (`declaration/enumeration.cpp`) | spec, sema, `diag/cxx_enum_fixed_converted_constant`, `cxx/run/dcl.enum-fixed-converted-constant-class` |
| /3 opaque-enum-declaration, redeclaration | standard; clang ([ext.gnu]): GNU `enum E;` | implemented; GNU `enum E;` redeclaration is [ext.gnu] | `EnumHeadMeaning::redeclaration_fault`, `EnumHeadMeaning::is_gnu_redeclaration_of`, `check_enumeration_redeclaration` (words the diagnostic) | spec, sema |
| /4 qualified enum-head-name | standard; clang ([impl.clang]): a using-declared name of the enumeration is a conflict, not a redeclaration | implemented (decltype start, scope enclosing, inline namespaces) | `enumeration_previously_declared` (`declaration/enumeration.cpp`) | spec, sema |
| /5 underlying type, enumerator types, constant expressions | standard | implemented; fixed: a converted constant expression ([expr.const]/10) by the conversion function [over.match.conv] chooses for the type; unfixed: an integral constant expression (class operands: the contextual conversion) | `enumerator_initializer` over `integral_constant_expression` / `converted_constant_expression` (`expression/constant-expression.cpp`: the class conversion, [dcl.enum]/6, the value), `converted_value` | `diag/cxx_enum_fixed_converted_constant`, `cxx/run/dcl.enum-fixed-converted-constant-class`, sema |
| /6 complete after the enum-base or `}` | standard | implemented | `EnumerationDeclaration::declare_head`, `EnumerationDefinition::finish` | sema |
| /7 underlying type not fixed, no type fits | standard; clang: -Wenum-too-large is a warning | implemented (clang's -Wenum-too-large is an extension warning) | `EnumerationDefinition::finish` / `choose_underlying` | sema |
| /8 values of the enumeration | standard (no rule of its own) | implemented where it is used (bit-field widths, conversions); no rule of its own | `expression/constant-evaluation.cpp`, `standard-conversions.cpp` | sema |
| /9 layout-compatible enumerations | not analysis (library traits) | not applicable to analysis (a definition for library traits); through `__is_layout_compatible` | `ext/clang/class-traits.cpp` | sema |
| /10 promotion, no conversion to a scoped enumeration | standard | implemented | `expression/standard-conversions.cpp`, `overload/implicit-conversion-sequence.cpp` | spec, sema |
| /11 scopes of names; hiding by enumerators in either order | standard; differs from clang where clang defers (table below) | implemented, also for names a using-declaration or using-enum-declaration brought; two declarations of one name where clang defers the conflict to the use (an enumerator declared after a using-declaration of another one) are rejected at the declaration | `EnumerationDefinition::check_name`, `Scope::prior_declaration`, `class/class-specifier.cpp`, `declaration/using-declaration.cpp` | `cxx/run/basic.scope.hiding-by-using-enumerator`, sema |
| enum.udecl/1 not dependent, reachable enum-specifier; CWG2621 (typedef-name, simple-template-id naming an alias) | standard; clang ([impl.clang], CWG2621); refused: names not resolvable at the definition, member alias templates (below) | implemented: a typedef-name, an alias template's specialization (also a member's, a namespace-qualified one, with defaults and cv; a private or protected member alias template is access-checked, [class.access]/4) at namespace, class and block scope ([ext:clang_later_edition_features]: `enum nested-name-specifier_opt simple-template-id`); a type that is no enumeration or an incomplete one is an error as clang's; dependence is that of the type the name resolves to ([temp.dep.type]/9, /10, [temp.alias]/2), judged at the template's definition (class or function template) by `dependent_using_enum`: a template parameter (type, non-type, template), a typedef member by the type it names, a member enumeration or class and the injected-class-name, a specialization of a class template of a dependent argument, an alias template's specialization by the type it is equivalent to (`Always<T>` of `template<class> using Always = E;` is `E`, accepted), a member of a non-dependent base hiding a parameter ([temp.local]/9); each one is reported at clang's position. Not judged (left to the instantiation, `Unknown`): a name the definition does not resolve, and a member alias template of the template being defined (`template<class U> using A = U; using enum A<T>;`; clang rejects it) | `using_enum_declaration`, `elaborated_enum_type`, `enum_named_by_template_id`, `dependent_using_enum` (`template/dependent-using-enum.cpp`), parser `using_enum_declaration` | `diag/cxx_enum_elaborated_typedef`, `diag/cxx_using_enum_template_id`, `diag/cxx_using_enum_dependent_type`, `diag/cxx_using_enum_dependent_by_type`, `diag/cxx_using_enum_alias_template_access`, `diag/cxx_using_enum_refused_names_nothing`, `cxx/run/using-enum-alias-template-access`, `cxx/run/using-enum-in-template-not-dependent`, `cxx/run/enum.udecl-through-const-alias`, `cxx/run/enum.udecl-alias-template`, sema |
| /2 as if by a using-declaration for each enumerator | standard | implemented | `using_enum_declaration`, `introduce_using` | `cxx/run/enum.udecl-unscoped`, `cxx/run/enum.udecl-class-scope` |
| /3 (note) members of the class, with the access of the declaration | standard; clang: the first base's binding | implemented: access is judged from the binding lookup selected ([namespace.udecl]/17, /19; [class.access.base]/5) | `LookupResult::bound_in`, `NameBinding::accessible_from`, `enumerator_value` | `diag/cxx_using_enum_access_through_base`, `diag/cxx_using_enum_private_enumerators`, `diag/cxx_using_enumerator_inaccessible_reexport`, `cxx/run/enum.udecl-access-through-base`, `cxx/run/namespace.udecl-enumerator-access-binding` |
| /4 (note) two using-enum-declarations of one name conflict | standard | implemented | `introduce_using` | `diag/cxx_using_enum_conflicts`, `diag/cxx_using_enum_repeated_*` |

Intentional clang behaviour ([impl.clang]) the code follows, each marked in
a comment where it is applied:

- a using-declarator of an enumerator and a using-enum-declaration of its
  enumeration are two declarations in a class (the standard has the second
  one using-declaration per enumerator), and the last one of the enumerator
  gives the binding its access (`introduce_using`);
- two bases that introduce one enumerator: the access is that of the first
  base's binding, the base path any accessible one (`base_member_merge`;
  the standard, [class.access.base]/5.4, accepts when any path does);
- a typedef-name or alias template specialization naming an enumeration is
  an enum-name of a using-enum-declaration (CWG2621);
- the later of two declarations of a name in one scope where clang reports
  the conflict only at the use (an enumerator after a using-declaration of
  a same-named one) is rejected here at the declaration.

Where the code reads a rule: how a using-declarator that names an enumerator
is introduced (namespace, class or block scope, the edition, the
enumeration of a base) is `SemanticAnalysis::enumerator_use`; the enum-head's
decisions (`is_gnu_redeclaration_of`, `redeclaration_fault`, `name_taken_by`)
are `EnumHeadMeaning`'s; the previous enumerator is an `EnumeratorValue`;
`EnumKind`, `EnumDeclarationKind` and `EnumPacking` replace the scoped, opaque
and packed flags.  The enumerator's name stays a `uint32_t` (the identifier
table's index): the front end has no typed identifier handle yet.

Still different from clang (each probed against clang 23 on 2026-12-19; `we`
is vcc, `clang` clang++-23 -std=c++20):

| program | clang | we | why |
|---|---|---|---|
| `enum class E{a}; using enum E; struct S{}; enum F{a};` (an enumerator after one a using-enum-declaration imported) | accepts; the use is ambiguous | rejects at the declaration, [basic.scope.declarative]/4 | clang defers the conflict to the use; the standard has it at the declaration, and a deferred ambiguity needs an entity for the pair that nothing here has |
| `namespace N{struct c{};} using N::c; int c;` | accepts (the variable hides the class) | refuses: a declaration conflicting with a name introduced elsewhere | `SemanticAnalysis::declare` (basic/translation-unit.cpp) has no record of a class a using-declaration brought; not a wrong accept |
| `struct B{enum G{a};}; struct D:B{ struct a{}; using B::a; };` | accepts | refuses: a using of a name the class declares that is no plain function | refused, not judged |
| `enum class E{a}; using enum E; struct a;` | accepts | refuses: a class declaration of a name bound by using | the elaborated-type-specifier path (`[basic.lookup.elab]`) does not know a using-bound enumerator hides it; refused, not a wrong accept |
| `template<class T> void a(T); enum E1{a};` (the enumerator after the template; the other order and the variable in both are rejected by both) | accepts | rejects, [basic.scope.declarative]/4 | clang is lax here |
| `enum E1{a}; template<class T> void a(T);` and the variable counterpart | rejects | rejects (was accepted before this change: `function_template_definition` now checks the name of a variable or enumerator) | `diag/cxx_function_template_enumerator_name` |

Probed against clang 23 on 2026-12-19, a function template beside an
enumerator or variable of its name: the variable in either order and the
enumerator declared before the template are rejected by both; the enumerator
declared after the template (first row of the function-template pair above) is
the one order where we differ (clang accepts it, we follow
[basic.scope.declarative]/4).

The basis column: **standard** the rule is the standard's text and clang
agrees; **clang** ([impl.clang], [ext.gnu]) where the code follows clang
because it differs from the standard or the standard leaves it open, marked
in a comment at the code; **refused** (an implementation limit) analysis stops
with a reason and concludes nothing, never a wrong verdict.
