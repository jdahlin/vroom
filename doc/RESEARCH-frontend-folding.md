# Constant folding in the front ends (research, 2026-12-07)

Question: should vcc fold essential constants in the front ends (C:
`src/frontend/c/`, C++: `src/frontend/cplusplus/`) instead of, or before,
the walker and VIR?  Read-only investigation; the only code change was a
temporary counter build (described under Measurements), not committed.

## 1. What is folded today, and where

| Place | Code | What it folds | Arithmetic |
|---|---|---|---|
| C constant evaluator | `frontend/c/constant-eval.cpp` (1650 lines, `constant_eval`, `constant_integer`) | ICEs, array bounds, case labels, enum values, `_Static_assert`, static initializers (address constants, `&a[3]`), `constexpr` (C23), `sizeof`/`_Alignof`, library calls (`library_call_fold`), builtins (`builtins-fold.cpp`, 450 lines) | `i128` truncated to the type; floats as double, long double/`__float128` through `softfloat.h`; pointers as symbol + offset; weak symbols kept unknown |
| C body folding | `frontend/c/function-body-fold.cpp` | `__builtin_object_size` and immutable locals after the body is parsed (an optimisation fact, deliberately a second evaluator) | its own walk over `cc::Value` |
| C AST | `frontend/c/expression.cpp` | nothing: `1 + 2` stays a `BINARY` node; `constant_eval` is called on demand (one call site in expression.cpp) | — |
| C++ analysis | `sema/expression/folding.cpp` (290 lines) used by `binary-expression.cpp`, `unary-expression.cpp` as the tree is built, and by `constant-evaluation.cpp` (9700 lines, `[expr.const]`) | every arithmetic operation on constant operands as it is analysed (`expression_meaning::evaluation == constant`), and the whole constexpr interpreter | integers sign/zero-extended to 64 bits, float/double as binary64 (float computed in float), `_Float16` rounded; long double, 128-bit integers and pragma-rounded FP are `unknown`; UB is `not_constant` ([expr.pre]/4) |
| C++ lowering | `lower/expression.cpp` (`semantic_node::Kind::constant`) | a node analysis found constant is lowered as a literal into C's AST | — |
| Walker | `codegen/walk/expression.cpp` `walk_integer_fold_t`, `walk_comparison_fold_t`, `walk_integer_value_evaluate_t`, `codegen_condition_fold` | integer `+ - * & \| ^ / % << >>` and comparisons whose operands are both `CODEGEN_VALUE_CONSTANT`, at every level including -O0, for types up to 64 bits (wide types go to `op_wbin`/`op_wcmp` before the fold); `__int128` only inside conditions (`walk_integer_value_evaluate_t`); dead branches of constant conditions | `i128` truncated to the type; `/` and `%` by 0 or by a signed -1 (any dividend) and out-of-range shifts left to run time; no floats, no `_BitInt` > 64 |
| VIR builder simplifier | `codegen/vir/rules.cpp` (since 2026-12-07 `vir/pass/simplify/rules.cpp`, on VIR) | constants that appear only after inlining or slot promotion ("what became constant only here: the walker folded the rest", line 368), `Fadd/Fsub/Fmul/Fdiv`, `Fext/Ftrunc`, identities | integer operations through the shared `common::integer_operate`, i32/i64 only; `fadd`/`fsub`/`fmul`/`fdiv` through the shared `common::float_operate` (to nearest even, in binary32 for F32), `ftrunc`'s rounding through `common::float_round`; `s2f`, `u2f` and `fext` still host conversions; NaN results left alone; FP folds skipped in a function with VIR's `fenv` flag, which the C front end does not set from `#pragma STDC FENV_ACCESS` |

So the same integer arithmetic exists **four times** (C evaluator, C++
`folding.cpp`, walker, VIR rules; VIR's now `common::integer_operate`, shared) and FP folding three times (C evaluator,
C++, VIR; VIR's arithmetic and narrowing now through `softfloat.h`, its
conversions from integers and `fext` still in the host's FPU).  Differences found:

- Widths: the C evaluator works in `i128`; the walker computes in `i128`
  but folds `__int128` only in conditions (arithmetic on wide types is
  emitted unfolded);
  C++ stops at 64 bits (`unknown`); VIR rules only i32/i64.
- Overflow: C++ reports signed overflow as `not_constant` (required: it makes
  an expression non-constant); the C evaluator wraps and warns; walker and
  VIR wrap (fine: UB at run time, any value will do, as LLVM does).
- Division: walker refuses `/0` and every signed `/ -1` and `% -1`, not
  only `INT_MIN / -1` (keeps the trap, folds less than it could); VIR's
  rules do not fold division at all.
- Floats: the walker does not fold FP; VIR folds F32 operations in host
  `float` and F64 in `double` (each in its own format, in the host's
  default rounding); C++ computes float in
  float; the C evaluator follows `FLT_EVAL_METHOD` and long double soft
  float.
- Pointers: only the front-end evaluators fold address constants; walker and
  VIR never fold pointer arithmetic on symbols (the linker does, via
  relocations).

## 2. What the languages require, and what clang does

Required in the front end anyway (no choice): C's ICEs (array bounds, case
labels, bit-field widths, enum values, `_Static_assert`, `_Alignas`), static
initializers (arithmetic and address constants), `constexpr` (C23), and in
C++ `[expr.const]` (constexpr/consteval, template arguments, `static_assert`,
`if constexpr`, narrowing checks, `noexcept(expr)`).  `__builtin_constant_p`
is answered by the evaluator when it can and otherwise left to the
optimizer (clang: `ExprConstant` first, then LLVM's `is.constant`
intrinsic folded late; vcc's walker answers it in the same two steps).

clang: Sema never rewrites the AST into folded literals.  `ExprConstant.cpp`
is the only evaluator (ICE, constexpr, initializers, `-Wshift-overflow` and
friends) and is *queried*; the AST keeps `1 + 2`.  CodeGen asks
`ConstantEmitter`/`tryEmitAsConstant` for initializers and constexpr
variables (the same evaluator), and otherwise emits IR; IRBuilder's
`ConstantFolder` folds instructions with constant operands as they are
created (so at -O0 `1 + 2` is already `i32 3` in the IR), and InstCombine
/SCCP fold what inlining exposes.  Diagnostics and debug info come from the
unfolded AST.  That is exactly vcc's present shape: evaluator in the front
end on demand, a builder-time fold (the walker ≈ IRBuilder's ConstantFolder),
and an optimizer fold (VIR ≈ InstCombine).  The C++ front end's fold-as-you-
analyse differs from clang but stays internal: it records the value on the
`expression_meaning`, and lowering emits it.

### What GCC and clang fold in their front ends

**Unverified:** written from memory of their sources and design history,
 not checked against GCC's or clang's source trees or run here.  Check file
 and function names before citing them.

**clang** never replaces a node with its folded value:
- `ExprConstant.cpp` is the one evaluator (ICE, constexpr, initializers,
  `__builtin_constant_p`, `-Wshift-overflow`, `-Wtautological-*`, array
  bounds, `enable_if`). Sema queries it through `EvaluateAsInt`,
  `EvaluateAsRValue` and `isIntegerConstantExpr`, and caches results for
  constexpr variables and `ConstantExpr` nodes. The bytecode interpreter
  (`lib/AST/ByteCode`, `-fexperimental-new-constant-interpreter`) is a second
  implementation meant to replace it, kept equal by running the same tests on
  both.
- CodeGen asks the same evaluator in a few places: `ConstantEmitter` for
  initializers and constexpr variables, `ConstantFoldsToSimpleInteger` to skip
  dead `if`/`?:`/`&&` arms even at -O0, and `tryEmitAsConstant` for references
  to constexpr variables.
- Everything else is IR. IRBuilder's `ConstantFolder` folds an instruction
  with constant operands as it is created, at -O0 too, and InstCombine and
  SCCP fold later.
- Every layer computes with the same `APInt`/`APFloat` types (rounding mode
  and the exception status are arguments). The rules for when to fold differ
  per layer, but there is one arithmetic implementation.

**GCC** folds in the front ends historically and aggressively, then made it
later and later to keep diagnostics:
- `fold-const.cc`'s `fold()` simplifies trees, not just constants: it
  reassociates, drops `x + 0` and canonicalises comparisons. Early on, the C
  and C++ parsers called it while building every expression. This lost the
  operands that diagnostics need and folded through things C does not call
  constant.
- C: since GCC 4.5 (Joseph Myers) the parser builds unfolded trees, wrapping
  operands that might be constant in `C_MAYBE_CONST_EXPR`. `c_fully_fold`
  folds a whole expression once it is complete, after the warnings ran, and
  ICEs are checked as a separate property (`int_operands`).
- C++: the "delayed folding" work (GCC 6, Jason Merrill and others) moved
  folding out of the parser. Constant expressions go through the constexpr
  evaluator (`constexpr.cc`, `cxx_eval_constant_expression`, which uses
  `fold` for the arithmetic). `cp_fold`/`cp_fold_function` fold each function
  body during genericization, before gimplification.
- `match.pd`, through `genmatch`, generates both `fold-const`'s tree
  simplifications and GIMPLE's `gimple_simplify`. The front-end fold and the
  optimizer's fold share one set of rules. Arithmetic is `wide_int` and
  `real.cc`/MPFR (honouring `-frounding-math`, `-ftrapping-math`).
- At -O0 GCC still folds while genericizing and gimplifying. This is why
  `gcc -O0` emits `mov $3` for `1 + 2`.

**What this means for vcc:**
- Both compilers moved away from folding inside the AST. GCC did it at real
  cost, after diagnostics broke; clang never did it.
- Both fold before or during IR construction regardless of level. vcc's
  walker plays that role.
- Both share one arithmetic implementation between the front-end evaluator
  and the optimizer: `APInt`/`APFloat` in clang, and `wide_int` plus
  `match.pd` in GCC.

That last point is the part vcc lacks, and step 1 below proposes it. GCC's
`match.pd` goes further than clang: one rule source for both the front end
and the IR. The vcc equivalent would be the VIR simplifier's rules driving
the walker's fold too. That is worth considering once the port lands, not
before.

## 3. Measurements

A scratch build with three relaxed atomic counters (walker integer
operations, walker folds of two constant operands, VIR `rules.cpp` late
folds), `v++ -c` one TU at a time, `nice`:

| Input | Level | walker integer ops | folded by walker | VIR late folds |
|---|---|---:|---:|---:|
| src/test/vcc (499 TUs) | -O0 | 355,329 | 27,493 (7.7 %) | — |
| | -O2 | 360,177 | 27,652 (7.7 %) | 50,647 |
| SQLite amalgamation | -O0 | 12,514 | 1,711 (13.7 %) | — |
| | -O2 | 22,360 | 3,038 (13.6 %) | 700 |
| Stockfish (18 TUs that compile) | -O0 | 4,135 | 295 (7.1 %) | — |
| | -O2 | 13,439 | 1,263 (9.4 %) | 190 |

(The walker's separate constant-comparison path counted 129 calls and no
folds: comparisons are folded through `codegen_condition_fold`, not
counted here.)

Reading:

- What a front-end fold would remove is the walker's column: 1.7 k binary
  nodes in all of SQLite (its 250 k-line amalgamation), 0.3 k in Stockfish
  (whose C++ front end already folds while analysing, so the C AST it gets is
  mostly folded; the 295 are lowering's own `sizeof`/offset arithmetic).
  None of these reach VIR or the emitted code even at -O0: the walker folds
  them before any instruction is made.  The saving is the walk over a few
  thousand AST nodes per TU, well under 1 % of a TU's front-end time (an AST
  node costs tens of nanoseconds; SQLite -O0 compiles in ~0.4 s).  Not
  measurable with the run-to-run noise of this shared machine, so not timed.
- The VIR column counts only the integer late folds (`rules.cpp` line
  368); those appear after inlining, slot promotion and value numbering, so
  a front end cannot fold them.  VIR's FP folds were not counted and are
  different: the walker emits FP literal arithmetic unfolded, and the
  simplifier folds two F32/F64 constants with no inlining needed.  Both are
  what the VIR simplifier port (`doc/PLAN-vir-passes.md`) owns.
- At -O0 and -O1 the VIR simplifier does not run (it is not a required
  pass; `pipeline.cpp` skips optional passes below -O2).  The walker has
  already folded every both-constant integer operation up to 64 bits.  What
  -O0 and -O1 leave unfolded is FP arithmetic on literals and `__int128`
  arithmetic outside conditions; clang folds those at -O0 through
  IRBuilder.  That is a code-quality gap below -O2, not a correctness one.

## 4. Risks of folding in the front end

- Diagnostics and locations: warnings such as `-Wshift-count-overflow`,
  `-Wdivision-by-zero`, `-Wconstant-conversion`, `-Wtautological-*` need the
  operands and their spellings; rewriting nodes into literals loses them
  (clang keeps the tree for this reason).  The C++ front end avoids it by
  keeping both the node and its value.
- `-O0` debug info: line rows come from statements, not from folded
  subexpressions; folding inside an expression changes nothing there.
  Folding a `const` local's reads (not required) would make gdb's view
  differ from clang's -O0; do not.
- volatile: an ICE never reads an object; folding through a `const
  volatile` object must stay forbidden (the C body folder already checks
  `AST_QUALIFIER_VOLATILE`).
- FP environment: vcc ignores `#pragma STDC FENV_ACCESS` (VIR folds FP in
  the host's default rounding and drops exceptions, `simplify.cpp:471`).
  C++'s `folding.cpp` already returns `unknown` under a rounding pragma.  A
  shared FP fold must take the pragma state as an input; the VIR fold should
  learn it too before FENV_ACCESS is supported.
- Signed overflow and UB: in a constant expression C++ must reject it,
  C must diagnose it (C11 6.6p4) but outside one it is run-time UB; a fold
  in ordinary code must not turn it into a diagnostic error.  Division by
  zero and `INT_MIN / -1` must keep their trap at run time (the walker does;
  clang emits the instruction too).
- Two evaluators diverging: every extra copy is another place where widths
  (i128 vs 64), float-in-float vs double, or `_BitInt` can disagree.  The
  divergence already exists four ways; adding a fifth front-end fold would
  make it worse.

## Recommendation

Do **not** add folding to the C front end's AST, and do not add a new
evaluator anywhere.  The required folds (ICEs, initializers, constexpr)
already happen on demand in the front ends, as in clang; the optional fold
of both-constant operations already happens in the walker at every level,
before any code exists, and costs nothing measurable.  The work worth doing
is to make the *arithmetic* one implementation:

1. One table of operations on constant values, in `common/` (no front-end
   types): integer ops on `(bits, signed, i128)` with an explicit result
   `{value, overflowed, trapped}`, FP ops on binary16/32/64/x87/128 through
   `softfloat.h` with a rounding-mode input and a "may raise" flag.  Each
   caller decides policy: C++ treats `overflowed` as `not_constant`, C warns,
   the walker and VIR wrap, everyone refuses `trapped`.
2. Switch the walker's `walk_integer_fold_t`/`walk_comparison_fold_t` and
   VIR's `rules.cpp` folds to it (byte-identical outputs: `src/scripts/vcc-same.py`),
   which also gives VIR i8/i16/i128 and division folds for free.  Do this as
   part of the VIR simplifier port, so the pass owns the fold from the start.
3. Switch C++'s `folding.cpp` and the C evaluator's binary and unary cases to
   it; the C++ 64-bit limit disappears (128-bit constants become constant).
   Gate: `cxx-sema.py --check`, `vcc-sema.py layout`, `vcc-ldconst.py`.
4. Fold FP literal arithmetic in the walker at -O0 through the same table
   (clang's IRBuilder does), with the FENV pragma state as input; test with a
   shape test that fails without it.
5. Later, when the VIR simplifier covers everything the walker folds, the
   walker's fold could go at -O2 and up, where the simplifier runs; at -O0
   and -O1 the walker keeps the table call (the simplifier does not run there).
   Not before: it would add instructions.

Steps 1-3 cut code (four integer folders become one plus thin adapters);
none changes what the front ends must evaluate.
