# VIR built through typed interfaces

Status: **proposal** (2026-12-11).  Steps TB0-TB5 below; nothing built yet.

Goal: an instruction that the verifier (`vir/verify.cpp`, SPEC-vir.md 12)
would reject cannot be written in the builders' source, wherever the source
already knows enough to tell; where it cannot, the error is reported where
the instruction is made, not by the verifier passes later.

## Today

Every builder ends in one call shaped like the record (SPEC-vir.md 3.1):

```cpp
uint32_t vir::insn_add(Function *f, Op op, Type ty, uint32_t fl,
                       uint32_t a, uint32_t b, uint32_t c);
```

`a`, `b` and `c` are a value, an immediate, a block id, a slot, a symbol
reference or an extra offset, by opcode; all are `uint32_t`.  The rules are in
the opcode table (`vir/opcode-table.cpp`: result types, operand kinds, flag
mask, effects), which only the printer, the parser and the verifier read, at
run time.  Nothing at a call site checks the operand count, the operand
kinds, the flags or the types.

The builders (counted 2026-12-11, emit calls by what their arguments spell
out):

| Builder | Calls | Opcode literal | Result type literal | Both |
|---|---|---|---|---|
| The walker's pre-IR (`codegen/vir/`, `virbuild_insn_append` and kin) | 362 | 341 (94%) | 257 (71%) | 244 |
| `codegen::FunctionBuilder` (`codegen/gen/function-builder.cpp`, `insn`) | 85 | 76 (89%) | 45 (53%) | 44 |
| `vir/inline.cpp`, `vir::Editor::insert`, the passes | few | mostly copied instructions | | |

The C++ front end (`frontend/cplusplus/vir-build/function.cpp`) does not
emit instructions: it calls `FunctionBuilder`'s operations (`binary`,
`compare`, `load`, `store`, `convert`, `offset`, ...) with
`codegen::Value{id, type}`, whose type comes from the C++ type at run time.
`Label` is already a type of its own.

## What can be checked at compile time, and what cannot

| Rule (SPEC-vir.md 12) | At compile time? |
|---|---|
| T1: the opcode allows the result type | where both are literals (two thirds of the calls) |
| T2: operand count; a value where a value belongs, a block where a block belongs | always, with distinct handle types |
| T2: the operand's type | where the operand's type is known statically (pointers, i32 compare results, the i64 of an offset); otherwise at the emit call |
| T3: flag bits allowed for the opcode | always, flags as a type per family |
| T4, T5: widths, constant sizes | partly (widths from `Scalar`) |
| S*, C*, D1, A1-A3, E*, G*, M1: blocks, dominance, branch arguments vs parameters, signatures, landing pads | no: properties of the whole function; the verifier keeps them |

So templates catch the local mistakes (wrong operand order or kind, a flag on
the wrong opcode, `add` of an `i32` and an `i64`, a value passed as a block
id) and leave the structural ones to the verifier, which PLAN-robustness.md
proposes to run on every compile.

## Lesson to keep

Typed entity handles in C++ sema were built and reverted (2026-12-04): they
were syntax over the same facts and did not read better.  Here the bar is
the same: every step must either remove a class of bug that can be shown with
a test that no longer compiles, or cut lines; a step that only renames
`uint32_t` does not land.  Each PR reports lines before and after and the
bugs it found.

## Steps

### TB0: the opcode table as `constexpr`

`vir::opcode_table` moves into a header (`include/vir/opcode-table.h`) as a
`constexpr` array built by a `consteval` function (no array designators,
which are not standard C++), so that templates can read a row.  The printer,
parser and verifier keep reading the same array; the `.cpp` goes.  Done when
`vir-test.py`, `vir-shape.py` and the suites are unchanged and
`static_assert`s on a few rows compile.

### TB1: distinct operand handles

Strong types for what an operand can be, each one `uint32_t` wide:

```cpp
namespace vir {
struct ValueId  { uint32_t id; };   // an instruction's result
struct BlockId  { uint32_t id; };
struct SlotId   { uint32_t id; };
struct SymbolRef{ uint32_t id; };
struct ExtraOffset { uint32_t at; };
struct Immediate { uint32_t bits; };
}
```

and a checked emit over the table's operand kinds:

```cpp
template <Op O, typename... Operands>
    requires operands_fit<O, Operands...>      // count and kind per row
ValueId emit(Function *f, Type t, Flags<O> fl, Operands... operands);
```

`Flags<O>` accepts only the bits of the row's `flags_mask` (the family types
`ArithmeticFlags`, `MemoryFlags`, `CallFlags`, ...).  When `t` is a
template argument too (`emit<Op::Add, Type::I32>`) T1 is a `static_assert`;
otherwise the emit checks it at run time (TB5; the 30% of calls whose type
is computed).  `vir::insn_add` stays as the one
untyped path, for the parser and for passes that copy an instruction.

First user: `FunctionBuilder::insn`'s 85 calls.  Done when they all go
through `emit`, a negative test (`src/test/vir/compile-fail/`, a
`bench/vir-test.py` mode that expects the compile to fail with a
`requires` message) covers each rejected shape, and the line count does not
grow.

### TB2: typed values where the type is static

```cpp
template <Type T> struct Ref { ValueId v; };     // a value known to be of type T
using Pointer = Ref<Type::Ptr>;
using Bool32  = Ref<Type::I32>;                  // compare results
```

Only for `FunctionBuilder` operations whose operand or result type is fixed
by VIR, not by the source language: `offset` (`Pointer`, i64 → `Pointer`),
`difference`, `compare` (→ `Bool32`), `branch_if` (`Bool32`), `load`/`store`
addresses (`Place::address` a `Pointer`), `stack_save`/`stack_restore`,
`frame_address`, `slot`, `symbol_address`, `thread_address`.  A `Value` of
dynamic type becomes a `Ref<T>` only through `as<T>(Value)`, which checks.
`binary`, `negate` and `convert` stay on `Value`: their type is the C++
type's.  Done when the C++ front end compiles against it with fewer explicit
`vir::Type::Ptr` mentions and the suites (`cxx-run.py -O 0123`,
`cxx-c-suites.py`, Stockfish) are unchanged.

### TB3: the walker's pre-IR

The same `emit` over `VirbuildPreirInsn`.  Only if CV (PLAN-cxx-vir.md) has
not removed the pre-IR by then: it is to go, so this step is the first to
drop.

### TB4: passes and the editor

`vir::Editor::insert` and the passes that make new instructions (not copies)
use `emit`.  Done pass by pass with the pass's PR, not as one sweep.

### TB5: the rest at the emit site

For what stays dynamic, a check in the untyped path: `vir::insn_add` checks
T1-T3 against the table with `VCHECK` (`common/fail.h`, every build, as
PLAN-robustness.md R1 asks), so a mistake fails with the builder's stack
instead of the verifier's block and index.  Its cost is measured with
`bench/vbench.py gate`; if it is over budget it runs only under
`-fvir-verify`.

## Measurements to report

- Lines in `codegen/gen/` and `frontend/cplusplus/vir-build/` before and after
  each step (the goal is fewer).
- Bugs found while converting, each with its test.
- The C++ front end's build time (`bench/vccbuild.py`), since templates over
  the table cost compile time; `bench/cxx-fe-bench.py` and `bench/vbench.py
  gate` unchanged (the handles are `uint32_t`; no run-time cost expected).
