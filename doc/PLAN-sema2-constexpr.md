# Sema2 constant evaluation: [expr.const]

Companion to [PLAN-sema2.md](PLAN-sema2.md).  Execution is separate from
constant-expression eligibility: lowering asks whether an expression can be
folded, the rules whether its evaluation meets a requirement.  They share the
machinery and differ in policy (`EvaluationPurpose`).

```text
rules/expression/constant-expression.cpp   ConstantExpressionRules: what a
    |                                      result means, diagnostics
context/evaluation/                        Evaluator: executes analysed nodes
    |                                      (EvaluationResult: a value, or why
    |                                      there is none)
model and Context's arithmetic             OperationValue, ConstantState
```

Paths are under `src/frontend/cplusplus/sema2/`.  Expression dispatch is an
exhaustive switch over `ExpressionKind`.  An evaluator takes resolved nodes:
it looks up no name, selects no overload, instantiates nothing and reports
nothing.

## Stages

| Stage | Work | Status |
|---|---|---|
| EC0 | The evaluator's clients and baselines | done |
| EC1 | Scalar evaluation extracted; notes from structured failures; lowering's second walker removed | done |
| EC2 | Values, objects, frames, constexpr calls (and code for constexpr functions) | done |
| EC3 | Statements, loops, mutation, control flow | done |
| EC4 | References, pointers, subobjects, lifetimes | done |
| EC5 | Constructors, aggregates, member functions, destruction | done but virtual bases |
| EC6 | Immediate functions, trial evaluation, the rest of [expr.const] | done |
| EC7 | Transient allocation and library exceptions | waits for `new` and `throw` |

EC2 to EC6 describe the first steps; what they refuse is superseded by
"Objects as bytes" below.

## EC0: clients and baselines (main at c1f2f16a6a)

`constant_value`, `is_constant` or `converted_constant` are asked by simple
declarations, array bounds, enumerators, bit-field widths, case labels and
`if constexpr`, `static_assert`, `noexcept(…)`, constraints, template
arguments, substitution and instantiation; `InitializationRules` itself asks
for narrowing and conversion warnings.  Lowering folds every expression it
emits and static initializers.

Baselines: `vtest sema2` 73 agree, 807 not yet, 98 not parsed, 0 wrong,
11284 refusals; `vtest sema2-model` 898 constant visits at depth 128.  EC1
changes neither.

## EC1: what changed

- One walk.  The purpose `Folding` leaves out what only [expr.const]/5
  forbids (`reinterpret_cast`, a value outside an enumeration's range),
  publishes nothing on variables and marks a node with no value, which keeps
  a tree's folding linear.
- Lowering now folds a comma operator, so `int c = ((void)0, 2);` is static
  data where it was refused as dynamic initialization.
- A rule explains a failure from the result it kept, without evaluating
  again.

## EC2: what runs

- A call of a non-member, non-variadic constexpr function with integral,
  enumeration or floating parameters and result (at most 64 bits), its body
  compound, declaration, expression, null and return statements.  Objects
  live on `context.scratch`; a step is a call or a statement; the limits are
  clang's (512 calls deep, 1048576 steps).
- Lowering emits a constexpr function where it is used and calls it; a static
  initializer it cannot fold is evaluated as a constant expression.
- `vtest sema2`: 73 to 76 agree, 11284 to 11005 refusals.

Refused: member functions, class, reference and pointer types, `__int128`,
an immediate function.  Notes have no "in call to" backtrace.  clang rejects
a constexpr function with no return statement where it is defined; sema2
only at a call.

## EC3: statements and modification

- `if`, `while`, `do`, `for`, `switch`, `break`, `continue`; assignment,
  compound assignment, `++` and `--` of the objects of the active calls
  ([expr.const]/5.16).  A block's objects end with it; a `switch` enters its
  body at the label, passing declarations over with no value.
- `vtest sema2`: 76 to 77 agree, 11005 to 11001 refusals.

## EC4: references and pointers

- A pointer or a reference holds a designator: the object's slot and serial
  number, so that one that outlives its object is found ([basic.life]).
- `&`, `*`, `==`, `!=`, reference parameters, variables and results; a null
  or dangling one read is not constant.  A call of a `nonnull` function with
  a null argument is not constant.
- [dcl.constexpr]/6: a parameterless function that always modifies an
  object outside it is diagnosed at its definition.
- Refused: arrays and pointer arithmetic, class members, addresses of static
  objects as results, temporaries bound to references.

## EC6: immediate invocations

- [expr.const]/13: a call of a `consteval` function outside an immediate
  function context is evaluated where it is analysed, and a constant stands
  in its place; `consteval` functions are not emitted.
- Refused: member functions and operators, results that are not integral or
  enumerations.  `is_constant_evaluated`, trial evaluation and the rest of
  [expr.const] remain.

## EC5: aggregates and member functions

- An object of an aggregate class is one slot per scalar, so a member is its
  object's slot plus an offset; initialization from a braced list, default
  member initializers, non-virtual member functions with `this`, and members
  of constexpr objects of static storage duration.
- Refused: constructors, destructors, base classes, unions, bit-fields,
  `mutable` members, arrays, class parameters, results and copies.

## EC5, second part: classes

- One routine initializes a class object: from a braced list, a trivial copy,
  a constructor, a call's result or zero-initialization.
- `constexpr` constructors with mem-initializers, base classes, destructors at
  the end of a block, class parameters, results, copies and assignment,
  temporaries, unions (one active member), `mutable`.
- Refused: a destructor of a member or base, a temporary or parameter with a
  destructor, virtual functions, bit-fields, reference members, arrays.
- Not lowered yet: a `constexpr` object of class type used at run time.

## EC6, second part

- `consteval` member functions, static member functions, constructors and
  overloaded operators are immediate invocations.
- `__builtin_is_constant_evaluated`: true in a constant evaluation, false in
  what runs.
- An immediate invocation in a default member initializer is evaluated; it
  is refused only when it has no constant value there.
- Taking a `consteval` function's address outside an immediate function
  context is an error.
- Not done: `if consteval` (C++23), "in call to" notes.

## Objects as bytes (M4)

- An object is the bytes it has on the target, a mask of those that hold a
  value, and the active member of each union in it (`evaluation/memory.h`).
  A pointer or reference is a 64-bit `ConstantAddress`: what it designates
  (an object of the evaluation, a variable, a function, a string literal, a
  kept temporary, a virtual table), an offset, a past-the-end mark and the
  union member it goes through.  `find_subobject` recovers the array or class
  around it.
- A constant variable of class, array or 128-bit type keeps its block
  (`Variable::constant_value` is its number).  Lowering writes the block as
  static data, its addresses as relocations (`lower/constants.cpp`); a local
  constexpr object is a copy of one.
- A 128-bit value has its high half beside the result (`wide.cpp`).
- `constinit`, constant destruction, `__builtin_bit_cast`,
  `__builtin_offsetof`, `__builtin_constant_p`, the string and memory builtins
  and `__builtin_*_overflow`.
- A specialization's body is instantiated when an evaluation calls it
  (`Context::define_function`, set by the layer above).
- P2564R3: a specialization of a constexpr template with an immediate
  invocation that is no constant becomes an immediate function.  One in a
  default member initializer waits (`Context::pending_invocations`) for the
  constructor or aggregate that uses it.

Refused, and what each waits for:

| Refused | Waits for |
|---|---|
| value-dependent expressions, non-type arguments of pointer, reference and class type | the templates package; `converted_constant` gives the value |
| a virtual call through a base that is not primary | secondary virtual tables |
| `new`, `delete`, `throw`, lambdas, `<=>`, pointers to members | their expressions |
| `long double`, `__float128`, `_Float16` values | a floating value wider than a double's bits |
| an operation where a pragma may have set the rounding mode | the pragma's scope |
| objects larger than an address's offset | nothing uses them but tests |

An implicit default constructor that would be an immediate function is
refused too.  "in call to" notes leave out member functions, specializations
and calls with a class, pointer, floating or character argument.

Instructions (`perf stat -e instructions:u`, whole `v++ -fsyntax-only`, in
millions; an empty file is 3.1):

| Program | sema1 | sema2 before | sema2 | clang 23 |
|---|---|---|---|---|
| collatz, integers in a loop | 1147 | 1033 | 986 | 3115 |
| fib(20), calls | 150 | 133 | 111 | 554 |
| a class added 5000 times | 124 | 124 | 117 | 769 |
| a loop of 100000 | 866 | 773 | 642 | 2213 |

"Before" is the byte representation without `local_value`, which reads a local
integer without asking what a class or a pointer needs.

## EC7: waiting

Compile-time allocation and library exceptions need `new`, `delete` and
`throw`, which sema2 does not analyse yet ([expr.new], [expr.throw]).  Storage
allocated in an evaluation is to be an object of `ConstantMemory`.

A bytecode or JIT engine waits for a profile showing dispatch dominates; no
instruction set or backend interface before that.
