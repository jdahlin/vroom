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
| EC2 | Typed values, objects, frames, constexpr calls (and code for constexpr functions) | |
| EC3 | Statements, loops, mutation, control flow | |
| EC4 | References, pointers, subobjects, lifetimes | |
| EC5 | Constructors, aggregates, member functions, destruction | |
| EC6 | Immediate functions, trial evaluation, the rest of [expr.const] | |
| EC7 | Transient allocation and library exceptions | |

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

## Still to decide in EC2

- A step, depth and memory budget; a status for an exhausted one.
- `Value` wider than 64 bits (`__int128` is refused today).
- Lowering emits no constexpr function and refuses a call of one; executing
  bodies is not enough for `int result = id(size);` to run.

A bytecode or JIT engine waits for a profile showing dispatch dominates; no
instruction set or backend interface before that.
