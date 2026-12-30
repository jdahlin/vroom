# PLAN-sema-migration: from the first C++ analysis to sema

Open steps with an issue: [#2113](https://github.com/jdahlin/vroom/issues/2113).

Status (2026-12-25): done.  The first analysis (then `sema/`, `sema.h`,
`emit/`, `vir-build/`, `abi/`) is deleted.  Its replacement was `sema2/` until
2026-12-29, when it took the name `sema/`; commits, branches and reviews before that
say `sema2`, and `sema` or `sema1` for the first.  It
was ported a subsystem at a time, the first analysis as the inventory of behaviour, the
standard deciding what is correct and clang as the oracle.  How that went, the
inventory and the packages M1-M11 are in this file's git history; the first analysis itself
is last at commit `289b103f21`.

## What went with the first analysis

Decided by the user on 2026-12-25: delete it at once and accept what only it
did.  Each has its issue.

| Gone | Now | Issue |
|---|---|---|
| C++ code for Windows (Microsoft names, vtables, RTTI, exceptions) | an error; `-fsyntax-only` works, C is as before.  macOS's is back, with exceptions | #2082, #2083, #2084 |
| `-fcxx-prefix=`, `vbuild --shared-prefix` | unknown options; the headers are analysed in each file | #2061 |
| Rules of C++98 to C++17 where they differ from C++20's | some are kept, by `language-features.h`; the rest follow C++20 | #1895, #1896 |
| `-Wpsabi`, and some warnings of later editions' features | not given | #1989, #2016 |
| The `cxx-sema` suite: verdicts, types, lookups and layouts of clang's tests in every edition | `vtest sema`: the error lines of the C++20 runs | #2163 |
| Most of `-fcxx-dump=`'s analysis outputs, `bindings` among them | `declaration-claims`, `lookup-claims`, `layout-claims` | #2163 |

sema also takes more time: 48 % more instructions than the first analysis on Stockfish at
`-O0`, and 1,209 G against 1,103 G on Skia's files (2026-12-23).

## Open in sema

- **Known missing in templates** (each refuses):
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
  comparisons or conditionals is given, as the first analysis gives none.
- **Left in dependent names** (each refuses):
  - another feature: a friend member template of a dependent class
    (friends); a
    pack expansion in a mem-initializer (variadics); a concept-id or a
    variable template-id invalid in a constraint (its parameter mapping), a
    constrained alias template and a dependent type-constraint
    (constraints); a constrained generic lambda in a template (lambdas).
  - of this feature, not done: the address of a conversion function beside
    conversion function templates ([over.over]); an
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
  - an error reported while a `Diagnostics::Trap` lives is swallowed and
    the program accepted: two were found and fixed, then every trap in
    sema was read (2026-12-22) and none is left; there is no check, so a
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
- [x] D6 mangling `qu` in signatures; diagnostics of the first analysis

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
it as the first analysis's `vir-build/wide.cpp` does.  What clang writes into static data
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
  splits into 64-bit registers.  sema has no Microsoft mangling yet, so the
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
  the builtins the first analysis folds or lowers, `__builtin_bit_cast`.  Refused, as
  the first analysis refuses them: x87 long double on MinGW; a System V union of
  `__float128` with an integer passed by value; `__builtin_*f128`.  A
  vector of long double or `__float128` has its lanes 16 bytes apart, each
  an object as `sizeof` counts it (`lower/vectors.cpp`, `words_*`).  clang
  packs the x87 ones 10 bytes apart in memory and, with AVX, returns two in
  st0 and st1: such a vector is not passed between the two compilers'
  objects.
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
    `__fp16`, a type vcc lacks; the first analysis has neither); the elementwise and
    reducing vector builtins of them; on arm64 a vector of 4 bytes
  - [x] Windows x64's passing of them (I4)
- [x] B1 `_BitInt(N)` up to 128 bits and, on x86-64, up to 8388608: beyond
  128 bits a value is an object of 64-bit words (`context/big-integer.h`,
  `lower/big-integers.cpp`); refused: the bit-counting elementwise builtins
  over 64 bits, enumerators of such a type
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
  `atomic/cxx_wide` (threads), `asm-shape/*-sema-atomics`,
  `diag/sema-atomic-ill-formed`

Differences and refusals that are left:

- An object of 16 bytes aligned to them is reached through libatomic's
  `__atomic_*_16` where clang calls them (builtins, and `+=`, `-=`, `&=`,
  `|=`, `^=`, `++`, `--` of an integer), else through the generic ones, on
  arm64 too (clang's inline `ldaxp`/`stlxp` there).  `++` of an atomic
  `__float128` calls the generic compare-exchange (clang: `_16`).
- Every operation is sequentially consistent, whatever order is asked, as
  the first analysis's (clang weakens them; on arm64 it is `ldr` for a relaxed load).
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

Each is to be implemented or refused.

- [temp.alias]/2, [temp.deduct]/8: a dependent use of a template that takes
  a constrained default is accepted where clang rejects it: with
  `B<T, U = A<T>>` and `A` constrained, `g<int>()` of a `g` that names
  `B<T>`, and `W<int>::type` where `using type = B<T>`.  The specialization
  kept for the instantiation holds every argument, so a defaulted one is not
  told from an explicit one.  Also a class template default that only a
  later redeclaration adds is not checked.

What the back ends read from C's types and symbols, not from the VIR, is a
trap: sema gives them none.  Found so: variadic, the 32-bit result, arm64's
result registers.  `VTEST_QEMU=1 vtest cxx-run` runs the programs as arm64.

## Decisions repeated outside the rules

`STYLE-sema.md`, "Give each decision an owner": the evaluator and the
lowering consume what the analysis decided.  `vtest --check layering` keeps both from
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
