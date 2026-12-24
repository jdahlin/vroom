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

Fixed (2026-12-24).  Each of them visited a member's class once per member, so
`struct Ti { Tprev a, b; };` doubled the work at every level.  Now
`is_empty`, `is_structural` and the implicit default constructor's use are
recorded in the class; one question about exceptions (`Effects`,
`context/exception-specification.cpp`) looks into a class once, and nothing
is recorded, since an exception specification may not be instantiated yet;
a walk over base classes enters a virtual base once; and the lists in a
list follow [over.best.ics]/4, which also refuses what was accepted wrongly
(`X x{{{1}}}`).  `IndexSet` (`model/index-set.h`) is the "met before?" of
all of them, of argument-dependent lookup and of using-directives, which
were cubic.  `vtest sema2-growth` holds each shape to its growth.

V8's eight largest sources showed two more, fixed the same day: every
default member initializer bound all of its class's again for every
constructor once a source location builtin was used anywhere (cubic, and
worse with several that name a place), and the parser passed over the whole
tree for its unparsed nodes at a name declared nowhere.

The review of those fixes listed more, fixed after them.  A deleted copy or
move member chosen while errors are trapped looked for the reason, for notes
nobody sees, at every level (three to five times the work a level); whether
a subobject deletes the destructor is recorded in the class now; the traits
that ask each subobject's class (unique representations, relocation, layout
compatibility, equality), const-default-constructible, inherited conversion
functions and the access to them ask each class once a question.  What is
left is the size of the object itself: `const T x{}` of an aggregate makes
an initializer for each of its 2^N members, as clang does at a dozen times
the cost.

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
