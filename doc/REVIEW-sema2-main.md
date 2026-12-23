# sema2 review of main, 23 December 2026

Main at `fb41d9314f`, after the eight refactorings of the previous review
landed (#1545, #1547). A sampled reading of class completion, calls,
templates, initialization, constant evaluation and lowering: for each
language fact, who decides it, when it is stable, who asks. Findings 1-4
were confirmed with small programs against clang 23 (x86-64 Linux,
C++20). The full suites were not run. Paths are relative to
`src/frontend/cplusplus/sema2/`.

**Deduplication 7.5/10, simplicity 7/10** (a judgement, not a measure).
The refactored parts hold. What is left is one pattern: a class property
decided once in `rules/class/class-completion.cpp` and again, differently,
by an older walk; and analysis state that an instantiation inherits from
the use that needed it.

**Status:** findings 1-4 are fixed, each with its program as a test
(`src/test/cxx/run/sema2-class-properties-of-subobjects.cpp`,
`src/test/diag/sema2-instantiated-body-apart-ill-formed.cpp`), as are the
destructor rows of the table and `repeated_base`. The text below describes
`fb41d9314f`.

## Wrong answers

### 1. A structural type has its own rule for constexpr destruction

`rules/template/non-type-arguments.cpp:43` accepts a class with a
non-trivial destructor only if a declared destructor is written constexpr.
A defaulted or implicit one can be constexpr too, which
`Class::has_constexpr_destructor()` already answers. Valid, refused:

```cpp
struct A { int x; constexpr ~A() {} };
struct B { A a; ~B() = default; };
struct C { A a; };
template <B> struct S {};
template <C> struct T {};
```

This is the bug fixed for literal types, in a third copy. Fix: ask
`has_constexpr_destructor()`.

### 2. Two answers to whether a destructor throws

`destruction()` (`rules/expression/type-relations.cpp:94`) answers the
traits, `destruction_throws()` (`context/exception-specification.cpp:115`)
`noexcept` and the lowering. The first visits no subobjects of a class
with a provided destructor, and leaves `nothrow` true when no
noexcept-specifier is written. [except.spec]/8 makes it the subobjects'.

```cpp
struct T { ~T() noexcept(false); };
struct S { T t; ~S() {} };
static_assert(!__is_nothrow_destructible(S)); // fails with sema2
static_assert(!noexcept(S()));                // holds
```

Fix: `destruction()` keeps access and deletion only, and takes the
exception from `exception-specification.cpp`.

### 3. Two answers to whether default construction is constexpr

`has_constexpr_constructor` (`rules/class/class-completion.cpp:115`)
counts every defaulted default constructor as constexpr, because "a
defaulted default constructor's subobjects are literal". A literal class
need not have a constexpr default constructor.
`constexpr_constructible` says the same of a class without constructors.
`default_constructs_constant` (`rules/class/implicit-members.cpp:840`)
visits the subobjects.

```cpp
struct L { constexpr L(int) {} L(); };
struct M { L l; M() = default; M(int); };
class N { L l; };
static_assert(!__is_literal_type(M)); // both fail with sema2
static_assert(!__is_literal_type(N));
```

Fix: a recorded property beside `constexpr_destructor`, read by both.

### 4. An instantiation inherits the state of the use that needed it

`TemplateRules::define` (`rules/template/instantiation.cpp:107`) resets
`unevaluated` and `constant_condition`. It does not reset
`decltype_unevaluated`, which `call_result`
(`rules/expression/decltype-operand.cpp:45`) compares with `unevaluated`.
A body instantiated for a `decltype` restarts at 0, so an unevaluated
operand in it is at depth 1 again and is taken for the outer operand's. Its
check is deferred to the outer trap, and a hard error becomes a
substitution failure:

```cpp
struct I;
template <class T> I g(T);
template <class T> auto f(T t) { return noexcept(g(t)); }
template <class T> auto h(T t) -> decltype(f(t));
int h(...);
int x = h(1); // clang: error in f's body; sema2 accepts, choosing h(...)
```

`int x = f(1);` alone is an error in both. `in_default_argument` leaks the
same way: `void f(int a = g(1));` refuses an ill-formed consteval call in
`g<int>`'s body as "not analysed yet in a default argument", where
`int a = g(1);` reports it. `requirement_unevaluated` has the same shape;
the one probe tried did not separate it.

Fix: one guard, say `InstantiationScope`, that sets every such field to
its value at namespace scope, used by each definition made on demand.
`instantiation.cpp` alone restores `unevaluated` in 11 places by hand.
Resetting only the two fields above leaves the next one to be forgotten.

## Exponential questions

Each of these visits a member's class once per member, so
`struct Ti { Tprev a, b; };` doubles the work at every level. sema2's user
time, one run each:

| Question | Where | N=12 | N=16 | N=20 |
|---|---|---:|---:|---:|
| `noexcept(T())`, destructors | `exception-specification.cpp:53` | 0.002 s | 0.029 s | 0.336 s |
| `noexcept(T())`, constructors | `exception-specification.cpp:25` | 0.002 s | 0.020 s | 0.249 s |
| `__is_trivially_equality_comparable` | `type-relations.cpp:550` | 0.015 s | 0.232 s | 3.717 s |
| `__has_unique_object_representations` | `class-traits.cpp:199` | 0.001 s | 0.015 s | 0.378 s |
| `__is_destructible` | `type-relations.cpp:94` | 0.001 s | 0.009 s | 0.062 s |
| structural type | `non-type-arguments.cpp:43` | 0.001 s | 0.004 s | 0.060 s |

Clang is exponential in the equality and unique-representation traits too
(5.98 s and 0.16 s at N=20) and flat, about 0.01 s, in the others.
`default_constructs_constant` has the same shape by reading, not timed.

The exception effects matter most: the lowering asks `destruction_throws`
again at each destruction it emits. Record each answer on the completed
class once it is stable. An exception specification not instantiated yet
is not stable: keep "unknown" out of the record.

## Smaller

- "Inline or constexpr" ([dcl.constexpr]/1) is spelled out for functions in
  `lower/lowering.cpp:109` and `:2136`, `lower/linkage.cpp:126` and
  `context/closures.cpp:34`. One query on `Function` would do; whether
  `is_inline()` itself can answer needs a look at its other callers.
- `Lowering::thunk_symbol` (`lower/virtual-tables.cpp`) searches every thunk
  made so far: quadratic in the thunks of a unit. By reading, not timed.
- `repeated_base` (`rules/class/class-completion.cpp:24`) still compares all
  pairs of base subobjects, as the previous review noted.

## What reads well

- Class completion is one function a property, in one place.
- The lowering and the evaluator include no rule and choose no overload in
  what was sampled: constructors and deallocation functions come recorded.
- `DecltypeOperand` and the deferred default arguments have an owner and a
  lifetime. Finding 4 is in what surrounds the first, not in it.

## Order

1. Findings 1-3: each deletes a second answer, with the program above as
   its test.
2. Finding 4: the guard, with both programs as tests.
3. Record the exception and destruction answers per class; the table's
   programs as a scaling check.
