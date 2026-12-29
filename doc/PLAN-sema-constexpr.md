# Sema constant evaluation: [expr.const]

Companion to [PLAN-sema.md](PLAN-sema.md).  Execution is separate from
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

Paths are under `src/frontend/cplusplus/sema/`.  Expression dispatch is an
exhaustive switch over `ExpressionKind`.  An evaluator takes resolved nodes:
it looks up no name, selects no overload, instantiates nothing and reports
nothing.

Status (2026-12-24): stages EC0 to EC6 are done (scalars, objects, calls,
statements, references and pointers, classes, immediate functions); of EC7,
allocation (`new`, `delete`, `std::allocator`) is done and `throw` is not.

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
| `throw` | constant evaluation of exceptions |
| an operation in a directed rounding mode | rounding modes in `common/constant-arithmetic.h` |
| objects larger than an address's offset | nothing uses them but tests |

An implicit default constructor that would be an immediate function is
refused too.  "in call to" notes leave out member functions, specializations
and calls with a class, pointer, floating or character argument.

Instructions (`perf stat -e instructions:u`, whole `v++ -fsyntax-only`, in
millions; an empty file is 3.1):

| Program | first analysis | sema before | sema | clang 23 |
|---|---|---|---|---|
| collatz, integers in a loop | 1147 | 1033 | 986 | 3115 |
| fib(20), calls | 150 | 133 | 111 | 554 |
| a class added 5000 times | 124 | 124 | 117 | 769 |
| a loop of 100000 | 866 | 773 | 642 | 2213 |

"Before" is the byte representation without `local_value`, which reads a local
integer without asking what a class or a pointer needs.

## Later

A bytecode or JIT engine waits for a profile showing dispatch dominates; no
instruction set or backend interface before that.
