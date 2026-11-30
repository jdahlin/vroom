# Conformance audit: [dcl.enum] and [enum.udecl] (C++20, n4861)

Date: 2026-11-30.  vcc at origin/main; reference compiler clang 23.

## Method

The verdicts come from the standard, not from a compiler.  For each
paragraph of `docs/cxx-spec/dcl/dcl.enum.md` and `enum.udecl.md`:

1. **Citations**: `[dcl.enum]/N` and `[enum.udecl]/N` in `src/`.
2. **Probes**: the paragraph's own examples, plus one small file for each
   "shall", "ill-formed" and rule about types, in `dcl.enum/`.  The
   prefix is the verdict the paragraph gives: `ok_` (well-formed) or
   `bad_` (ill-formed).  `dr2621_` depends on a later defect report.
3. Each probe is run through `vpp -x c++ -std=c++20 -fsyntax-only` and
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
  accepts it; /4 excludes an enumeration "introduced by a
  using-declaration" (src/test/cxx/sema/known-differences.txt).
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
for f in docs/audit/dcl.enum/*.cpp; do build/linux/src/vpp -x c++ -std=c++20 -fsyntax-only $f; done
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
