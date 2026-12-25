# PLAN-sema2-migration: the old analysis's behaviour ported to sema2 in bulk

`PLAN-sema2.md` says what sema2 is and how it is built; this plan says how
the old analysis (`sema/`, `sema.h`, `emit/`, `vir-build/`, `abi/`:
"sema1" here) is worked through until nothing in it is missing from sema2.
The unit of work is a subsystem, read whole and ported whole, not one
refusal.  sema1 is the inventory of behaviour, the standard decides what is
correct, clang is the independent oracle, sema2's layers and
`STYLE-sema.md` are the target.  sema1 and the default stay in place
until "Switching" below is met.

## The inventory

`src/scripts/sema2-port.py` reads both analyses with libclang and keeps
`src/scripts/data/sema2-port.tsv`: a row per function of sema1 (a stable
ID from its file and signature, its lines and package) with a status:

- `ported`: its behaviour is in sema2, at the place named
- `partial`, `missing`: the note says what is left
- `replaced`: sema2 does it another way; the note says which
- `obsolete`: it served sema1's own structure; the note says what
- `out-of-scope`: an edition before C++20, or a target sema2 lacks
- `unclassified`: nobody has read it

`update` takes in changed sources, `set` records a judgement, `report
[--since REV]` counts, `graph` gives calls and shared state, `candidates`
same-named functions (to look at: a name proves nothing).  A row is set by
someone who has read both sides and has a test that shows it.

Measured at the start (`c96e85c7ed`): 3,925 functions, 164,494 lines,
26,717 calls.  934 functions (96,899 lines, 20 of 22 packages) are one
cycle, and 507 of the 537 members of `SemanticAnalysis` in use are used by
more than one package: sema1 cannot be cut along its own calls.  sema2's
interfaces (`rules/*/*.h`) are the cut, so a package is ported against
those and may refuse (`not_yet`) at the edge of another.

## Verification

Both analyses run on the same input; nothing is compared by reading.

| suite | question | today |
|---|---|---|
| `vtest sema2` | clang's C++20 tests: the same error lines as clang | ratchet |
| `vtest sema2-programs` | which of `cxx/run`'s C++20 programs compile | ratchet |
| `vtest sema2-run -O L` | those, built, run, clang's symbols | all pass |
| `vtest sema2-claims` | types of declarations, resolved names and class layouts against sema1's, in partly refused files too | all agree |

`sema2-run` and `sema2-claims` are not in `src/ci-tests.cmake`
(found 2026-12-24): only `sema2`, `sema2-programs` and `sema2-model` are, so CI
compiles the programs but does not run them.

Outcomes are kept apart: agree, refused (`not-yet`, with the subclause),
not parsed, rejected (clang compiles it: sema2 is wrong), crash, wrong
result.  A refusal may become an agreement and nothing else: when lifting
one uncovers a wrong rule, the rule is fixed or refuses.  A place where
sema1 is the one that is wrong goes in
`src/test/cxx/sema2/claims-intended.tsv` with the clause.

Not covered by a claim yet: the types and values of expressions (a sema2
expression has one token of place, not a range), and names of classes in
types.  Constants show through `static_assert`, conversions and value
categories through the overloads they select.

## Packages

In dependency order; packages on one line are independent of each other
apart from the central headers.

| | package | sema1 | sema2 files owned | needs |
|---|---|---|---|---|
| M1 | function types, attributes, enumerations, pointers to members | `declaration/` declarator-meaning, decl-specifier, attribute-specifier, enum*, parameter-declaration-clause, type-id; `expression/pointer-to-member-*`; `exception/noexcept-specifier.cpp` | `rules/declaration/*`, `lower/mangling.cpp` | |
| M2 | initialization | `declaration/` initializer, structured-binding, placeholder-type-specifier, default-argument | `rules/initialization/*`, `rules/declaration/placeholder-deduction.cpp`, `lower/` of aggregates | |
| M3 | classes | `class/*` | `rules/class/*`, `storage/` layout, `lower/` of vtables and special members | |
| M4 | constant evaluation | `expression/constant-*`, `folding.cpp` | `rules/expression/constant-expression.cpp`, `constant/` | `PLAN-sema2-constexpr.md` |
| M5 | new, delete, exceptions, lambdas | `expression/` new, delete, destructor-call, lambda-*, closure-type, throw; `exception/try-block.cpp`; `basic/allocation-functions.cpp` | new files | |
| M6 | templates and constraints | `template/*`, `instantiation.cpp` | `rules/template/*` | M1, #1522 |
| M7 | expressions, conversions, overloading, comparisons | `expression/*`, `overload/*`, `class/conversion-function.cpp`, `defaulted-comparison.cpp` | `rules/expression/*`, `rules/overload/*`, `rules/conversion/*` | M1 |
| M8 | names: using, unnamed and inline namespaces, linkage, friends | `basic/*`, `declaration/` using-declaration, namespace-definition, linkage-specification | `rules/basic/*` | |
| M9 | extensions, builtins, traits | `ext/*` | `rules/expression/builtin-call.cpp`, `type-traits.cpp` | M7 |
| M10 | statements, coroutines | `statement/*`, `coroutine-definition.cpp` | `rules/statement/*` | M5, M6 |
| M11 | lowering, ABI | `emit/*`, `vir-build/*`, `abi/*` | `lower/*` | each package lowers what it adds; what is left is swept here |

Risks: M3 and M4 touch `storage/` most; M6 is the largest and its order of
instantiation is where sema1's regressions are; M1's function type gains
fields that every compare, print and mangle must read.

### How a package is done

1. Read its sema1 files whole, and the tests that name them
   (`git log -S`, `src/test/cxx/run`, `src/test/cxx/sema`): each regression
   test there is a case the port must keep.
2. Settle what the central headers need (`model/`, `storage/storage.h`,
   `context/context.h`) first, as one small commit.
3. Translate whole algorithms onto sema2's views, handles and results.
   Cite the clause; what is left refuses with `not_yet`.
4. `vtest sema2 sema2-programs sema2-run sema2-claims sema2-model diag`,
   `--check spec-refs` (not part of `--check all`), and before a push the
   asan build, `g++-14 -fsyntax-only` and `cxx-run --msvc-root`; fix the
   differences in batches; `--bless` what was gained.
5. `sema2-port.py set` for each function read.  `vtest --check all`.

A package is finished when every row of its files has a status other than
`unclassified` and `missing`, no program in `programs.tsv` is refused for its
subclauses or rejected in its rules, and `sema2-run` passes at `-O0` and
`-O2`.

## Status

| date | rows judged (lines) | `cxx/run` compile | rejected, crash | `vtest sema2` agree | refusals |
|---|---|---|---|---|---|
| 2026-12-22, start (`c96e85c7ed`) | 0% | 300 of 3,204 | 116 | 108 of 978 | 9,493 |
| with #1522 | 0% | 390 of 3,228 | 126 | | |
| M10 on M4's base (443 of 3,231) | statements and coroutines all, 40% of the statements ported | 467 of 3,235 | 90 | 152 of 978 | 8,394 |
| with M2 | | 719 of 3,241 | 50 | 189 of 978 | 7,492 |
| with M1 | | 871 of 3,254 | 26 | 210 of 978 | 7,199 |
| with M3 | 11.5% | 1,214 of 3,269 | 18 | 231 of 978 | 6,868 |
| with M8, M9 | | 1,646 of 3,281 | 7 | 286 of 978 | 5,698 |
| M3, second round | | 1,796 of 3,292 | 7 | 303 of 978 | |
| with M5 | 14.5% | 2,002 of 3,310 | 7 | 382 of 978 | |
| with vector types | | 2,067 of 3,315 | 7 | 382 of 978 | |
| with classes, lambdas, templates and names (thread_local, attributes) | | 2,790 of 3,356 | 2 | 503 of 978 | 3,191 |
| 2026-12-23, with R1-R20 (the remaining programs) | | 3,429 of 3,429 | 0 | 660 of 1,017 | 2,391 |
| 2026-12-23, with module units | | | | 689 of 1,017 | 2,104 |
| 2026-12-23, with defaulted comparisons | | | | 699 of 1,017 | 2,046 |
| 2026-12-23, with undefined used entities, static tuple bindings | | | | 736 of 1,017 | 1,721 |
| 2026-12-24, with construct_at, _Generic, unexpanded packs, declaration rules | | | | 752 of 1,017 | 1,685 |
| 2026-12-24, structured bindings of nothing, `for co_await`, expansions a placeholder is deduced from, `-Wkeyword-macro`, exception specifications of named specializations | | | | 763 of 1,017 | 1,716 |
| 2026-12-24, with clang's check of never-constant functions, string literals evaluated twice, recovery after failed initializers | | | | 768 of 1,017 | 1,716 |
| 2026-12-24, qualified pseudo-destructors, layout-compatible unions, constrained non-generic lambdas, template arguments that name union members, unnamed classes' linkage | | | | 787 of 1,017 | 1,590 |
| 2026-12-24, enumerations defined outside their namespace, reference-temporary traits of conversions, init-captures in the lambda-declarator, atomic placeholders | | | | 798 of 1,017 | 1,501 |
| 2026-12-24, unsatisfied assignability constraints explained, unresolved names compared by what they find, lambdas whose body no constexpr function has, friends and declarators qualified by decltype | | | | 806 of 1,017 | 1,487 |
| 2026-12-24, with #1573 and #1579 (redeclarations and specializations, lambdas in signatures, constraints, immediate functions, inherited constructors, clang's DR tests; the list is in #1573) | | 3,759 of 3,760 | 0 | 950 of 1,017 | 325 |

Module units (`rules/module/export-declaration.cpp`): the parser recognizes
the module-keyword and import-keyword, and sema2 has the rules of
[module.unit], [module.interface] and what [basic.link] says of a named
module.  vcc writes and reads no compiled module interfaces, so an import, and
an implementation unit's implicit one, is clang's "module not found"; the code
of a module unit refuses (its names' mangling carries the module's, and it has
an initializer of its own).

Defaulted comparisons (`rules/class/defaulted-comparison.cpp`): a `<=>` of
any return type but a reference; one whose definition is ill-formed is an
error at its first use; one defaulted after its first declaration, a class
template's member among them; one declared before its class; the implicit
`==` of a `<=>` that is virtual or overrides.  Left, each refused: a
reference return, an ill-formed virtual one, an ill-formed subobject
comparison under `auto`, and the constant evaluation of one declared again
after its class (clang 23 calls it undefined, a FIXME of its own).

M10's coroutines came after M5 (`rules/declaration/coroutine-definition.cpp`):
the analysis only, as in the old one; lowering refuses a coroutine's code, and
a coroutine in a template refuses.  M10 left out: conditions and range iterators of class type that need conversion
functions or overloaded operators, structured bindings and implicit move
(M2), braced-init-list ranges, variable length arrays outside a local's own
type, `clang::musttail`, `clang::code_align`, register variables.

## Where it stands (2026-12-24)

- **Results**, x86-64 Linux: `vtest sema2` 950 of 1,017 agree, 43 not yet, 24 not
  parsed, 0 wrong, 0 crash, 325 refusals; 3,759 of 3,760 programs compile
  (`static-local-of-uncalled-function` is refused), and `sema2-run -O 2` passes;
  `sema2-run -O 0`, which also compares symbols with clang's, fails 25;
  `sema2-claims` 4,802 files, 0 differ.
- **The refusals** by subclause: [expr.const] 81, [dcl.attr.grammar] 63,
  [ext:gnu_vector_size] 55, [ext:gnu_attributes] 12, [ext:clang_vla] 11,
  [lex.name] 10, [namespace.udecl] 9.
- **Whole features missing**: compiled module interfaces, so every import, and code for
  module units; code for coroutines (they are analysed);
  function multiversioning; `_BitInt` over 128 bits; blocks; structured exception
  handling; on the Microsoft target exceptions and dynamic `thread_local`.
- **The inventory**: 489 rows ported, 379 replaced, 395 partial, 182 missing, 40
  obsolete, 22 out of scope and 2,418 not classified.  Many notes on "missing" rows
  are out of date, so the counts say how much was compared, not how much works.
- **V8** (15.9.135, `packages/` port, feature `sema2`; 2026-12-23): all 2,079
  C++ files compile, `d8` links and runs.  Its own `mjsunit`: default 9,415
  of 9,416, stress 9,358 of 9,359, jitless 7,957 of 7,958; the one,
  `maglev/regress-569376794-1`, is stack use, not sema2's (TODO.md, "Stack
  frames of large functions").  A clean build is about 30 minutes at `-j 5`.
- **Known missing in templates** (each refuses):
  - `rules/class/class-specifier.cpp`: an explicit specialization written in
    a class template.  It needs the specialization kept with the template and
    looked for when the member template of a specialization is specialized.
  - a constrained member function template specialized for one
    specialization of its class: refused because clang rejects it, though
    [temp.expl.spec] seems to allow it.
  - friends: `friend void A<T>::f();` with a head of its own
    (`dependent_member_friend`), a friend member of a dependent class, an
    access in a class template one of whose specializations is a friend
    (`rules/class/access.cpp`), a constrained friend template that is only
    declared, or that two declarations declare, a friend function two
    specializations define or declare differently.
  - `rules/initialization/`: an enumeration's and a constructor argument's
    value-dependent narrowing.
- **Instantiation depth**: `instantiation-depth-1000` passes with a few
  kilobytes of an 8 MB thread stack to spare; what grows a frame of
  `instantiate_class` or `instantiate_member` turns it into a refusal.
- **Left beside the conditional operator**: the `__builtin_common_type`
  builtin template (traits); `__builtin_constant_p` of an address as a
  number (builtins); `static_assert((&f) < (&f))` of functions after a
  declaration on its line is kept as tokens (parser).  No -W warning of
  comparisons or conditionals is given, as sema1 gives none.
- **Left in dependent names** (each refuses):
  - another feature: a friend member template of a dependent class
    (friends); a local enumeration of dependent values (local entities); a
    pack expansion in a mem-initializer (variadics); a concept-id or a
    variable template-id invalid in a constraint (its parameter mapping), a
    constrained alias template and a dependent type-constraint
    (constraints); a constrained generic lambda in a template (lambdas).
  - of this feature, not done: the address of a conversion function beside
    conversion function templates ([over.over]); a template named without
    arguments in a class with dependent bases (-fms-compatibility); an
    invalid requirement in a class template's member ([expr.prim.req]); a
    lambda default template argument naming a local class object; a member
    template beside a using-declaration's of the same parameters and another
    template-head length; a member enumeration of a dependent enum-base
    declared, then defined, in its class; a member enumeration defined with
    C linkage; the type of a dependent expression substituted for `auto`
    (`dcl.spec.auto.postponed-hidden-friend-multi`); a redeclaration whose
    return type is a dependent expression ([temp.over.link]); a signature
    with some dependent expressions ([abi:expressions], four programs).
- **Wrong symbols**: none left in `cxx/run` at `-O0` nor in `cxx/mangle`
  (2026-12-24).  Differences from clang known, none in a test unless named:
  - a lambda in the default argument of a member template's template
    parameter is clang's `UlvE0_`, numbered in the class and weak; here
    internal, `$_0` (clang's `SemaTemplate/GH176155.cpp`)
  - `decltype(x)` of a lambda's parameter in its constrained return type;
    `decltype(this)` in a const member template's trailing requires-clause
  - through alias templates: a return type; an alias of an alias; a member
    template whose alias arguments depend on its class's parameters alone;
    `sizeof...` partly expanded (`sPDpT0_E`); `size_type{size_type()}`
  - `$_N` is counted per pattern
- **Lambdas, open**: a generic lambda in an alias template with a dependent
  argument is rejected; a local class in an inline function that is no
  template; a member alias template used from a template.
- **Open dependencies**:
  - parser: `T::T z = x;` as a statement is kept as tokens (ill-formed).
  - codegen: an explicit instantiation's constructors and destructors are
    not in clang's C5/D5 comdat groups.
  - declarations: `operator new` with a dependent first parameter is
    accepted.
  - names: an `extern "C"` variable declared in two namespaces is two
    entities, [dcl.link]/7 says one (functions and a second definition
    likely too).
  - builtins: lowering refuses `__cpuid`/`__cpuidex` with two or three
    operands and `xgetbv`.
  - claims: most observations one side alone has are unexamined
    (`vtest sema2-claims --observations` lists them).
  - an error reported while a `Diagnostics::Trap` lives is swallowed and
    the program accepted: two were found and fixed, then every trap in
    sema2 was read (2026-12-22) and none is left; there is no check, so a
    new trap ends before its rule reports anything.

## Conditional operator and composite types

One composite pointer type ([expr.type]/3) for every user: conditional,
relational, equality, three-way, pointers to members
(`rules/conversion/composite-types.cpp`).  The cv-combined type and
reference-compatibility of similar types ([conv.qual], [dcl.init.ref]/4)
live there too and replace the copies in the casts and reference binding.
[expr.cond] is `rules/expression/conditional-operator.cpp`.  It decides once:
both operands of the node are already of the result's type and value
category (copy-initialized, bound, converted), so constant evaluation and
lowering only choose one.  GNU `a ?: b` is the same node with a `common`
operand, evaluated once, which the condition and the second operand are
made of (as an assignment's right operand is shared); a substitution keeps
it shared.  [impl.clang], where clang differs from n4861, is followed: a
cv-qualified difference of glvalue bit-fields gives a prvalue (/3 is not
applied), a sequence of /4 is formed to no array or function type, an array
level whose bound differs adds `const` in a composite type, and an
assignment to a conditional of bit-fields is a constant expression's alone
(clang has no code for it, and its error is the lowering's).

### Checklist

Mark: [x] implemented and probed, valid and invalid, against clang;
[ ] not yet; [-] another feature (named).

Composite types ([expr.type]/3-4, [conv.qual])
- [x] C1 null pointer constants and std::nullptr_t: with pointers, members,
  each other
- [x] C2 cv void* with object and void pointers; no void* with a function
  pointer
- [x] C3 noexcept function pointer with function pointer; member function
  pointers of related classes
- [x] C4 base and derived class pointers (ambiguous, inaccessible, unrelated)
- [x] C5 cv-combined multi-level pointers; not similar is ill-formed
- [x] C6 arrays of known and unknown bound at any level
- [x] C7 pointers to members: same and derived classes, data, function,
  cv and multi-level member types

Operators that use them
- [x] U1 `==` `!=` of pointers, pointers to members, nullptr_t
- [x] U2 `<` `>` `<=` `>=`: pointers, function pointers (accepted; clang warns, neither sema does), no null
  pointer constant, no member pointer
- [x] U3 `<=>` of pointers and arrays, enumerations, bool, narrowing; no
  function, member or null pointers
- [x] U4 class operands: built-in candidates of comparisons with composite
  pointer types

[expr.cond]
- [x] E1 /1 condition contextually converted to bool (class, nullptr,
  errors)
- [x] E2 /2 void and throw operands (class, bit-field and lvalue others)
- [x] E3 /3, /5 bit-fields: result bit-field, promotion, `&`, sizeof,
  reference binding, assignment (constant evaluation; code has clang's
  error)
- [x] E4 /4 conversion sequences between class operands: related classes,
  cv, lvalue, xvalue, prvalue targets, conversion functions, constructors,
  ambiguity, both directions
- [x] E5 /4 [dcl.init.ref] glvalues differing in qualification (arrays,
  noexcept, multi-level pointers)
- [x] E6 /5 glvalue results (scalar, class, array, function), value category
- [x] E7 /6 built-in candidates for class operands: arithmetic, pointer,
  member pointer, scoped enumeration; ambiguity
- [x] E8 /7 arrays, functions, lvalue-to-rvalue, usual arithmetic
  conversions, enumerations, pointers, members, nullptr_t; errors
- [x] E9 class prvalue results: copy or move of a glvalue operand, elision
  of prvalues, deleted and inaccessible constructors
- [x] E10 overloaded and braced operands
- [x] E11 GNU `a ?: b`: scalar, pointer, class, lvalue, vector condition,
  member function pointer, evaluated once
- [x] E12 vector conditions and vector operands

Dependence, evaluation, lowering
- [x] D1 type- and value-dependent operands; instantiation
- [x] D2 constant evaluation: every form, only the chosen operand
- [x] D3 temporaries only in the branch taken, their destructors, lifetime
  extension by a reference
- [x] D4 narrowing and constant conversions through a conditional
- [x] D5 lowering at -O0 and -O2: values, glvalues, class objects, member
  pointers, bit-fields
- [x] D6 mangling `qu` in signatures; `-fsema2` diagnostics of sema1

## Dependent names

One representation for a name written where lookup waits for the
instantiation: a `DependentName` type, its qualifier (the placeholder type
when none is written: a member of a dependent object), its name, and its
template argument list (a list of no template, `Specializations::pack`;
none: no `<...>`; a conversion-function-id's list is the type converted to).
Types, `DependentScopeName` and `DependentMember` expressions and dependent
template template-arguments hold it, and one substitution resolves it: the
qualifier and arguments substituted, the name looked up in the class, the
arguments then matched against what it found.

### Checklist

Mark: [x] implemented and tested, [ ] not yet, [-] another feature (named).

Qualifiers ([expr.prim.id.qual], [basic.lookup.qual])
- [x] Q1 nested-name-specifier of a simple-template-id, dependent or not, after a
  dependent one (`A<T>::B<U>::`, `T::template X<U>::`), `template` ignored
- [x] Q2 decltype-specifier as qualifier, dependent and not; /1: class or
  enumeration; chains after it
- [x] Q3 declarator-id and class-head-name qualifiers naming a template's
  member (out-of-class definitions), `template` not allowed there
  ([temp.names]/4)
- [x] Q4 [basic.lookup.qual]/1: only types, namespaces, templates of types
  before `::`; errors for others

Types ([temp.res], [dcl.type.simple], [dcl.type.elab])
- [x] T1 `typename Q::name`, `typename Q::template X<args>` and chains
- [x] T2 [temp.res]/4-5: the implicit-typename contexts (class-or-decltype,
  elaborated, nested qualifiers, namespace- and member-declaration
  decl-specifiers, parameters, trailing return, type-parameter default,
  new-type-id, defining-type-id, the four named casts); /6 elsewhere it is no type
- [x] T3 `typename` of a non-dependent name: its type, access, errors
  (a non-type found, template without arguments)
- [x] T4 elaborated-type-specifier of a dependent qualified name, class-key
  and `enum`; with simple-template-id; agreement of the key at instantiation
  (/2: typedef-name is ill-formed, /3)
- [x] T5 functional cast `typename Q::name(…)` and `{…}`
- [x] T6 [temp.dep.type]/1-3: the current instantiation by injected name,
  `A<params>`, equivalent arguments, nested class through it, partial
  specialization; /7: a member it lacks and no dependent base is ill-formed
- [x] T7 /6: members of an unknown specialization through the current
  instantiation with a dependent base
- [x] T8 template-argument of pointer/reference parameter naming a member of
  the current instantiation is dependent ([temp.dep.temp]/3)

Expressions ([temp.dep.expr], [temp.names], [expr.ref])
- [x] E1 `T::name` value: static data member, enumerator, static member
  function (address and value), non-static member unevaluated (`sizeof`,
  `decltype`), `&T::m` pointer to member (data, function), `&T::f` overloaded
  with a target
- [x] E2 `T::name(…)`: static and non-static (implicit object) member
  functions, static member objects called, types as functional casts
  (ill-formed without typename)
- [x] E3 `T::template f<args>` value, address, call; variable templates;
  member templates
- [x] E4 `T::operator@`, `T::operator@<args>`, `T::operator T`, `&T::operator@`
- [x] E5 `x.template f<args>(…)`, `p->template f<args>(…)`, not called
  (`&`-less uses of variable templates)
- [x] E6 `x.Q::name`, `x.template Q<args>::name`, object dependent or not,
  qualifier dependent or not
- [x] E7 `x.operator@(…)`, `x.operator T()`, `x.template operator T<U>`
- [x] E8 destructors: `p->~T()`, `x.T::~T()`, `x.Q::~Q`, `T::U::~U`,
  `~X<args>`; pseudo-destructor of a scalar
- [x] E9 `.`/`->` on the current instantiation: found members, unknown
  specialization (dependent base), `this->template f<args>()`
- [x] E10 [temp.dep.expr]/2: `this` in a template's member is type-dependent
  (`int x = *this;`)
- [x] E11 [temp.dep.expr]/3: template-ids dependent in unqualified calls,
  member template-id with type-dependent arguments
- [x] E12 value-dependence of qualified ids ([temp.dep.constexpr]): array
  bounds, non-type arguments, case labels, static_assert, enumerator values,
  `sizeof`, `noexcept`

Template names ([temp.arg.template])
- [x] N1 template template-argument `Q::template X` or `Q::X`, dependent
- [x] N2 as a default template argument of a template template-parameter
  (`= T::template Base`)

Declarations and other places
- [x] D1 base-specifier of a dependent qualified name / template-id /
  decltype
- [x] D2 mem-initializer naming a dependent base by qualified name, alias,
  template-id, decltype
- [x] D3 using-declaration of a dependent qualified name, `typename` form,
  constructors (`using T::T;`), operators, conversion functions, packs
- [x] D4 friend declarations of dependent qualified names (class and function)
  (`template<class U> friend class A<T>::B;`, a friend member template of a
  dependent class, is refused: friends; clang turns access control off)
- [x] D5 member using of an enumerator, `using enum` of a dependent name
- [x] D6 the same names in requires-expressions, decltype, noexcept, default
  arguments, default member initializers, lambdas

Lookup ([temp.res]/9, [temp.dep.candidate], [temp.nondep])
- [x] L1 non-dependent names bound at the definition: names declared later are
  not found
- [x] L2 dependent calls: definition context plus ADL at instantiation
- [x] L3 [temp.dep]/4: dependent bases are not examined by unqualified lookup
- [x] L4 [temp.local]: injected-class-name as template-name; hiding of
  template-parameter names by base members (/9)

Mangling ([abi:mangle.name], unresolved-name)
- [x] M1 dependent types with template-ids, decltype qualifiers
- [x] M3 alias templates in a signature's expressions, a substituted
  qualifier's written levels (what is left: Wrong symbols above)
- [x] M4 a concept's arguments as written, not converted
- [x] M2 dependent expressions: scoped names with arguments, member access,
  operators, conversions, destructors

## Arithmetic types

The feature: long double, `_Float16`, `__bf16`, `__float128`, `__int128`,
`_BitInt(N)`, `_Complex`, `_Atomic(T)` and the atomic builtins on them.

Design.  One type holds a constant of any scalar type, `ConstantValue`
(`model/constant-value.h`), two words: of an integral or enumeration type
its mathematical value in 128 bits (extended as the type's signedness
says), of `float` and `double` the bits of a double in the low word, of
long double and `__float128` binary128 bits (`common/softfloat.h`, which
holds every x87 value exactly), of a pointer or a glvalue its
ConstantAddress.  It is what evaluation returns and what the model's
accessors answer.  Inside an evaluation a value is one word in a register
and, of a two-word type (`Type::has_two_words`: `__int128`, long double,
`__float128`; `_BitInt` of 65 to 128 bits later), its other half in
`high_half`.  The arithmetic of every type is one (`SourceReader`'s
`converted_value`, `binary_value`, `unary_value` over
`common/constant-arithmetic.h`), in the target's format of each type.

Records keep 64 bits and do not grow.  Of a two-word type they are the
index of the value among the translation unit's wide constants
(`storage/wide-constants.h`, interned, so equal values have equal indexes
and template-argument equivalence stays a comparison of the bits).  The
record's type says which it is (a literal, a constant node, a template
argument, a case label by its switch's condition); an enumerator's record
says so itself, its enumeration's underlying type not being known before
the closing brace.  A variable of a two-word type keeps its constant as a
memory object, as a class does, and so does a `_BitInt` of more than 128
bits.  In lowering a value wider than a register is an object and an
expression's value its address (`held_in_memory`); `lower/wide.cpp` passes
it as sema1's `vir-build/wide.cpp` does.  What clang writes into static data
is constant evaluation's (`EvaluationPurpose::StaticData`); lowering writes
the bytes and relocations of its answer.

### Checklist

Mark: [x] implemented and probed against clang; [ ] not yet.

- [x] S1 static data folded by the one evaluator (`static-data.cpp`)
- [x] I1 `__int128`: operators, conversions, compound assignment, `++`,
  `--`, comparisons, conditions, `switch`
- [x] I2 `__int128`: calling convention (x86-64 and arm64 Linux), variadic,
  `va_arg`, aggregates, arrays, exceptions, static data
- [x] I3 `__int128`: narrowing checks, their messages and
  -Wconstant-conversion
- [x] I4 `__int128` under Microsoft's convention (clang-cl's and vcc's
  objects mixed, run under Wine; `long double`, `_Float16`, `__bf16` and
  classes of one too).  Refused there: vectors of `__int128`, which clang
  splits into 64-bit registers.  sema2 has no Microsoft mangling yet, so the
  mixes are `extern "C"`
- [x] I5 an enum-base of 128 bits (enumerators, narrowing, increment,
  switch); a template argument of more than 64 bits ([temp.arg.nontype],
  symbols as clang's); a case label and a case range of more than 64 bits
  (compared in turn: `Lowering::wide_dispatch`)
- [x] I6 bit-fields of `__int128` (every width, straddling words, volatile,
  constant evaluation, packed layouts)
- [x] I7 the builtins on `__int128`: the overflow checks with operands and
  result of any mix of types, the bit counts, swaps, stdbit functions,
  rotations and alignments (`__atomic_*` and `__sync_*`: "Atomics")
- [x] I8 vectors of `__int128`: operators, comparisons, lists, splats,
  conversions, shuffles, constant evaluation, passing.  Refused: the
  elementwise and reducing builtins of them; on arm64 a class holding one
  (clang passes it as `i128`s, by none of the AAPCS64's rules).  A literal
  operator takes no `__int128` parameter in clang; literal operators are not
  analysed at all ([over.literal], not of this feature)
- [x] I9 a failed static_assert comparing 128-bit values gives clang's
  operands' note and no second error.  An overflow's note does not give the
  value (clang's has more than 128 bits): "outside the range of
  representable values of a 128-bit integer type"
- [x] L1 long double (x87, binary128, double by target) and `__float128`:
  literals, operators, conversions, narrowing, overloading, constant
  evaluation and static data, lowering (`lower/wide.cpp`,
  `lower/extended-floating.cpp`), calling convention (x86-64 and arm64
  Linux), `va_arg`, classes, unions, exceptions, templates and mangling,
  the builtins sema1 folds or lowers, `__builtin_bit_cast`.  Refused, as
  sema1 refuses them: x87 long double on MinGW; a System V union of
  `__float128` with an integer passed by value; vectors of long double or
  `__float128` (the vector feature); `__builtin_*f128`.
- [x] F1 `_Float16`, `__bf16` (x86-64 and arm64 Linux; probed against
  clang++-23 by output bits, symbols, errors and caller/callee mixes):
  - [x] literals (`f16`, rounded once), conversions to and from every
    arithmetic type (no `_Float16`/`__bf16` conversion, ambiguities,
    narrowing and messages)
  - [x] arithmetic with clang's excess precision (x86-64 both, arm64
    `__bf16`; none with AVX-512 FP16), compound forms, `++`/`--`,
    comparisons, NaN payloads
  - [x] constant evaluation and static data; classes, unions, arrays,
    `new`, member pointers, exceptions, `va_arg`, templates and template
    arguments, built-in candidates of a class converting to one
  - [x] calling convention (SSE; arm64 h registers and homogeneous
    aggregates), mangling (`DF16_`, `DF16b`, arm64's `u6__bf16`) and the
    type_info of `__bf16`, a unit's own
  - [x] `_Atomic`, the atomic builtins and fetch operations
  - [x] the NaN, infinity, classification and comparison builtins
  - [x] vectors: initialization, operators (excess precision), comparisons,
    subscripts, shuffles, `__builtin_convertvector`, calls
  - [ ] refused: `__builtin_fabsf16`, `__builtin_copysignf16` (they return
    `__fp16`, a type vcc lacks; sema1 has neither); the elementwise and
    reducing vector builtins of them; on arm64 a vector of 4 bytes
  - [x] Windows x64's passing of them (I4)
- [x] B1 `_BitInt(N)` up to 128 bits (wider ones refuse)
- [x] C1 `_Complex`, imaginary literals: of every integer and
  floating-point type, through analysis, constant evaluation, lowering,
  calls (`__va_arg`, exceptions) and mangling
- [x] A1 `_Atomic(T)` and the atomic builtins: "Atomics (A1)" below

## Atomics (A1)

`_Atomic(T)` and the atomic builtins ([ext:clang_atomic], [ext:gnu_library_builtins]).

Design.
- Type: `CompoundKind::Atomic`, its element the value type T (cv-unqualified,
  non-array, non-reference, non-atomic, trivially copyable); the atomic
  type's own cv-qualifiers are the compound's.  `Context::layout` gives it
  clang's layout: T's size rounded up to a power of two and aligned to it up
  to 16 bytes, T's own layout beyond.  It is no scalar, arithmetic, class or
  fundamental type, as in clang's traits.
- The implicit load is one place: the `LvalueToRvalue` of a glvalue of a
  non-class atomic type has the value type, so every operator that converts
  its operands reads atomically without knowing.  The implicit store is a
  `ToAtomic` conversion (prvalue T to prvalue `_Atomic(T)`) that
  initialization applies; overload resolution ranks as for T.  A prvalue of
  atomic type converts to nothing (clang).  Deduction, `auto` and `decltype`
  keep the atomic type.
- A prefix `++`/`--` is an lvalue of the value type (clang); assignment and
  compound assignment are lvalues of the atomic type.  The value read from
  one of these is what it stored, not a second load.
- Lowering: an atomic value is its T's (the same scalar or object).  One
  read-modify-write (`lower/atomic-operations.cpp`) serves compound
  assignment, `++`, `--` and the builtins: VIR's instruction where there is
  one (add, exchange), else a compare-exchange loop; libatomic for a size
  other than 1, 2, 4 and 8 or an object aligned less than its size.
- Constant evaluation reads an atomic object as its T and refuses (as clang)
  to write one; of the builtins only the lock-free queries are constant.
- A class with a member of an atomic class (or an array of one) has copy
  and move constructors that are not deleted and count as trivial (the
  traits, overload resolution); their definition, which a use needs, is
  ill-formed (`Function::Defaulted::atomic_copy`).
- An atomic class is clang's: it takes no braced-init-list, is read only
  through the builtins, its members have no access, and a by-value parameter
  takes a prvalue of the atomic type alone.

### Checklist

Probed against clang++-23 (output at -O0 and -O2, errors and warnings,
symbols; calls between clang's and vcc's objects on x86-64 and arm64).

- [x] the type: both spellings, layout, every refused value type with
  clang's message, cv, typedefs, pointers, references, members, arrays,
  template arguments, deduction, partial specialization, substitution,
  printing, `U7_Atomic`
- [x] values: initialization (static and constant too), load, assignment,
  compound assignment, `++`, `--`, conversions, overloading, conditions,
  conditional, comma, comparisons, captures, parameters and results,
  `sizeof`, `alignof`, the type traits, constant evaluation
- [x] `__c11_atomic_*`, `__atomic_*`, `__sync_*` (the sized forms too) and
  the lock-free queries, on 1 to 8 bytes by instructions, else libatomic
- [x] tests: `cxx/run/atomic-operations`, `atomic-mangling`,
  `atomic/cxx_wide` (threads), `asm-shape/*-sema2-atomics`,
  `diag/sema2-atomic-ill-formed`

Differences and refusals that are left:

- An object of 16 bytes aligned to them is reached through libatomic's
  `__atomic_*_16` where clang calls them (builtins, and `+=`, `-=`, `&=`,
  `|=`, `^=`, `++`, `--` of an integer), else through the generic ones, on
  arm64 too (clang's inline `ldaxp`/`stlxp` there).  `++` of an atomic
  `__float128` calls the generic compare-exchange (clang: `_16`).
- Every operation is sequentially consistent, whatever order is asked, as
  sema1's (clang weakens them; on arm64 it is `ldr` for a relaxed load).
- A template argument that `_Atomic(T)` does not take gives the general
  substitution error, not clang's message.
- Refused, of other features: `_Atomic` written after `&` (the parser keeps
  it as tokens; ill-formed); an atomic class through an ellipsis, and as a
  parameter or result on Windows (not run there); `_Atomic(_BitInt)` (B1);
  an explicit cast of a complex value to `_Atomic(_Complex)` (C1).
- libstdc++'s `<atomic>` is not analysed yet for other features' reasons:
  type traits of expressions, several traits, a dependent signature
  expression (`<type_traits>`).

## Intentional differences from clang

- A member access's template-parameter qualifier in a signature
  (`decltype(t.T::m)`): vcc writes `srT_`, the ABI's <unresolved-type>;
  clang writes the parameter's spelling (`sr1TE`), so that two declarations
  that differ in it mangle differently.
- A vector `a && a` or `a || a` is a mask, -1 in each true element, constant
  or not.  Clang folds an initializer of a `const` vector to 1 and computes
  -1 for the same expression at run time.

## Known silent differences

Each is to be implemented or refused; none may stay when sema2 becomes the
default.

- For the Microsoft ABI target sema2 names its symbols as Itanium does, so
  its objects only link with each other (the `sema2-*` programs of
  `cxx/run` run there for that reason).
- For the same target a class with virtual bases has the Itanium layout, not
  vbptr and vtordisp (sema1 too, TODO.md); a bit-field in such a class is
  refused.

- [temp.alias]/2, [temp.deduct]/8: a dependent use of a template that takes
  a constrained default is accepted where clang rejects it: with
  `B<T, U = A<T>>` and `A` constrained, `g<int>()` of a `g` that names
  `B<T>`, and `W<int>::type` where `using type = B<T>`.  The specialization
  kept for the instantiation holds every argument, so a defaulted one is not
  told from an explicit one.  Also a class template default that only a
  later redeclaration adds is not checked.

Refused for the Microsoft ABI target, where sema1 has them: exceptions,
dynamic thread_local variables, `__float128` and some vector and `__int128`
passing.  Classes passed and returned by value and pointers to members
(of virtual functions too) are done (2026-12-23), compared with cl 19.52's
output; left of them: pointers to members of a class that is incomplete or
has virtual bases, and `this` before the result's address in a member
function that returns a class in memory.  Bit-fields
of MinGW's Microsoft layout are refused too.  The programs of `cxx/run`
that need one of these say `cxx-run-requires: os!=windows`; drop that when
it is done.

What the back ends read from C's types and symbols, not from the VIR, is a
trap: sema2 gives them none.  Found so: variadic, the 32-bit result, arm64's
result registers.  `VTEST_QEMU=1 vtest sema2-run` runs the programs as arm64.

## Decisions repeated outside the rules

`STYLE-sema.md`, "Give each decision an owner": the evaluator and the
lowering consume what the analysis decided.  `cxx-layering` keeps both from
including `rules/`, but not from deciding again.  A search on 2026-12-22 (not
a line by line audit) found seven places; all are fixed:

| decision | made by | recorded in |
|---|---|---|
| a virtual destructor's deallocation function ([class.dtor]/16, /7) | `AllocationRules::destructor_deallocation` | `Class::deallocation`, `lacks_deallocation` |
| how a deallocation function is called ([expr.delete]/10, [expr.new]/28) | `usual_parameters`, now under `rules/` | `DeleteForm`, `NewForm` |
| a class's default constructor and its default arguments | `use_default_constructor` | `Class::default_construction` |
| a function of the x86 headers | its declaration | `Function::header_instruction` |
| which x86 operation, atomic or foldable builtin | the generated table | `BuiltinDescriptor` |
| `std`, `__fundamental_type_info` | their declarations | `Namespace::is_std`, `Class::is_fundamental_type_info` |
| what a complete class is: standard-layout, abstract, literal, its special members trivial, its destructor constexpr or restricted ([class.prop], [class.abstract]/4, [basic.types]/10, [special]) | `ClassCompletion::complete` | `ClassProperties`, read by `Class::is_standard_layout`, `is_abstract`, `is_literal`, ... |
| a replaceable allocation function ([new.delete]) | `AllocationRules::recognize`, at its declaration | `Function::is_replaceable_allocation` |
| the function a default argument waits for ([dcl.fct.default]) | `bind_default_arguments` | `DeferredDefault::function` |

The first and third had accepted ill-formed programs: a deleted, ambiguous,
inaccessible or unsuitable `operator delete` of a class with a virtual
destructor, and a subobject with several default constructors.  Beside them,
[class.virtual]/17 (deleted and non-deleted overriders) was not checked.
The last three rows came from a review on 2026-12-23.  With them, three
operations that several rules repeated have one definition: a decltype's
operand (`DecltypeOperand`), what a statement's header holds
(`each_in_header`), and the substitution of template arguments, whose mode is
a parameter (`ArgumentMatching`).

## Switching

sema2 becomes the default when all of this holds; then sema1 (`sema/`, `emit/`,
`vir-build/`) is removed.

| Criterion | Today (2026-12-24) |
|---|---|
| **Debug information**: `-g` gives what the old path gives (PLAN-debuginfo.md) | Done (2026-12-25): `-g` selects sema2 as everything else does.  Lines, scopes, types, variables, `this`, captures (`lower/debug-information.cpp`); every debug suite passes, Stockfish's `-g` objects verify |
| **Editions**: C++11 to C++26 in sema2 | C++20 and later.  Decided 2026-12-24: the older ones may be worse in sema2 at first and follow later |
| `vtest cxx-run` and `cxx-sema` give at least sema1's results with `-fsema2` | `cxx-run` at every level: all.  `cxx-sema`: all but GH176155.cpp (Wrong symbols) |
| `sema2-run` at `-O0` and `-O2` and `sema2-claims` pass in CI | `cxx-run` runs sema2 now that it is the default, no symbol differs; `sema2-claims` is not in CI |
| The packages of `packages/` build and run | V8 does; the others not recorded |
| Compile time and peak memory at most sema1's on Stockfish and OpenTTD | Skia's files: 1,209 G instructions against 1,103 G (2026-12-23) |
| The Microsoft target: names, layout with virtual bases, exceptions | Itanium names and layout there |
| `-fcxx-prefix=` (`vbuild`'s prefixes) works, or goes | refused |
| Every inventory row judged, none in scope `missing` or `partial` without a reason | 2,418 of 3,925 not classified; judge them or drop this criterion |
| `-fcxx-dump=` (the claims of `cxx-sema` and `sema2-claims`, `vref`) reads sema2 | the old analysis alone |
| Apple targets: `__builtin_arm_clz`, array cookies, constructors that return `this`, dynamic `thread_local` | the old analysis alone |
| Nothing outside `sema/` includes its headers | sema2 and the preprocessor do (syntax parts, `ext/clang/feature-checks.cpp`) |

The default changes before all of this holds (decided 2026-12-24): C++20 is
the default edition, and C++20 and later go to sema2 unless the command has
`-g`, `-fcxx-prefix=` or `-fcxx-dump=` or a Windows or Apple target.
`-fsema2` and `-fno-sema2` select the analysis, the last one wins.  The table
is what stands between here and removing sema1.

Tests that sema1 passes and sema2 does not, as the default: one,
`cxx-sema`'s GH176155.cpp, which needs LLVM's test suite and so is not run in
CI.  At the switch there were 28 in `cxx-run`, 7 in `cxx-mangle-unit`, 124 in
`diag`, 36 in `cxx-spec` and 17 in `cxx-sema`.

What sema1 fixed after sema2 was written has to be looked for in sema2 before
sema1 goes: the pull requests 1587 (V8 and Skia's symbols) and 1594 (ABI tags
in closure names, the depth of friend checks).
