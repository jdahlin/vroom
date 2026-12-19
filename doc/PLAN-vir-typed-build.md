# VIR built through typed interfaces

Status: **started** (2026-12-11): TB0 and TB1 done; TB2 done in `vir::emit`, its front-end half measured and not done; TB5 done; TB3 and TB4 proposed.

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

### TB0: the opcode table as `constexpr` (done 2026-12-11)

`vir::opcode_table` is in `include/vir/opcode-table.h`, which `vir.h`
includes: a `constexpr std::array` that a `consteval` function fills from
the rows (`opcode_rows`, the same `VIR_OPCODE_ROW` list as before), so that
templates can read a row and `opcode_info` is `constexpr`.  Placing the rows
checks them at compile time: a second row for an opcode, or a row for a
target opcode, stops the compile (it was silently the last one before).
`vir/opcode-table.cpp` keeps what goes with the table (type and condition
names, `opcode_find`, `operand_type_fixed`) and a few `static_assert`s on
rows.  Verified: the 256 rows are byte for byte the old table's (both dumped
and compared); a duplicated row fails to compile; build, `cplusplus-check`,
`vir-test.py`, `vir-shape.py`, `vcc-ctests.py` at `-O0` and `-O2`,
`cxx-run.py -O0123` pass; `quality.py` and `cxx-lint.py` add nothing over
main.

### TB1: operand handles and a checked emit (done 2026-12-11)

`include/vir/build.h`: `vir::emit<Op::X>(f, [type,] flags, operands...)`
takes the row's non-empty operands in order, each as its kind asks:
`vir::TypedValue` (id and type; `codegen::Value` is now this type), an
integer for an immediate, `vir::BlockId` (a `Label` converts),
`vir::Extra` (lists, signatures, groups), `vir::AsmTemplate`,
`vir::SymbolRef`.  A wrong count or kind does not compile (a `requires` on
`OperandsFit`, read from the `constexpr` table of TB0); an opcode with one
result type (`icmp`, `ptradd`, `br`, ...) takes no type and gives its own.
`vir::emit_of<Ops...>(f, op, ...)` is the same for an opcode chosen at run
time, each of `Ops` taking those operands.  What depends on values is
checked with `VCHECK` as the instruction is made: the result type against
the row (T1), each value's type against its kind with the verifier's own
`vir::operand_type_fits` (T2), the flags against the row's mask (T3).

Changed from the proposal: no `SlotId` (a slot is an immediate of
`slotaddr`, a constant `FunctionBuilder` makes through `constant_add`) and
no `Flags<O>`: every flag word `FunctionBuilder` passes is computed
(`memory_flags`, a condition code), so a compile-time type would only wrap
them; the run-time check covers them.

Result:
- `FunctionBuilder`'s 84 instruction sites go through `emit` (75) and
  `emit_of` (9); `insn` is gone.  function-builder.cpp 2011 -> 1976 lines,
  gen.h +8; build.h is 249 new lines, which TB3 and TB4 reuse.
- Found: the C++ front end built `asm` and `proj` of type `i16x8` (an
  `int16x8_t` output of `<arm_neon.h>`'s zip; `vcc/neon_zip` as C++), which
  T1 rejects: main compiles it without `-fvir-verify` and fails with it.  The
  arm64 lowering handles it, so the table now allows `i16x8` there
  (SPEC-vir.md 7.5.1a; test `src/test/vir/ops-asm-i16x8.vir`, which main's
  verifier rejects).
- Tests: `src/test/vir/compile-fail/` (nine shapes: a value as a block, an
  extra as a block, a number as an extra list, an index without its type,
  a symbol as a template, an operand missing or one too many, a type for
  `icmp`, `emit_of` over opcodes with other operands), each compiled as it
  is and with `-DWRONG`, which must fail (the CTest entries `vir-compile-fail-*`; `vtest vir` drops `compile-fail/*.cpp`).
- Verified: `cxx-run.py -O 0123` 11088 passed, `cxx-c-suites.py` as main
  (the same 10 regressions against its passing list, which main has too),
  Stockfish -O2 node count = clang++'s, `vcc-ctests.py` -O0/-O2/-O3 with
  `-fvir-verify -fvir-check`, `vir-test.py` 460, `vir-shape.py`,
  `cplusplus-check`; user instructions over 300 `cxx/run` compiles at -O0
  +0.2% (the checks).

### TB2: typed values where the type is static (2026-12-11: the emit half done)

Done, in `include/vir/build.h`: `vir::Ref<T>` is a `TypedValue` whose type
is in its C++ type (`vir::Pointer` is `Ref<Type::Ptr>`); a `TypedValue`
becomes one only explicitly, through a constructor that checks the type.
`vir::emit` of an opcode with one result type returns that `Ref`
(`icmp` a `Ref<I32>`, `ptradd` a `Pointer`, `psub` a `Ref<I64>`), and a
`Ref` operand whose type the operand kind cannot take does not compile (a
compare's result as `ptradd`'s address, an address as its offset).  Tests:
`compile-fail/compare-as-address.cpp`, `pointer-as-offset.cpp`,
`untyped-as-pointer.cpp`.  build.h +69 lines.

Not done: `FunctionBuilder`'s operations and the C++ front end on `Pointer`.
Measured by doing it (2026-12-11): with the address parameters of `offset`,
`copy`, `fill`, `load_vector`, `store_vector`, `stack_restore`,
`difference` and `Place::address` typed `Pointer`, the front end
(`frontend/cplusplus/vir-build/function.cpp`) had 219 errors and
FunctionBuilder 45; typing the front end's `Address::at` too brought the
front end to 139, and each round of declarations moves more.  The rest are
addresses whose type only the C++ type knows: a pointer loaded from memory
(`b->load({.scalar = Scalar::Ptr})`: vtables, VTTs, `this` adjustments,
array cookies), parameters and call results; each would be an explicit
`Pointer(...)`, which checks at run time what the `VCHECK` in `emit`
already checks.  Typing only the results (slot, symbol_address, offset,
compare, ...) breaks 14 places and checks nothing in the front end.  So the
front end stays on `Value`: the bar of this plan (a class of bug that no
longer compiles, or fewer lines) is not met there.  Worth trying again only
with a typed load of a pointer (`load_pointer`) and the front end's own
`Address` used for every address, as a refactoring of its own.

### TB3: the walker's pre-IR

The same `emit` over `VirbuildPreirInsn`.  Only if CV (PLAN-cxx-vir.md) has
not removed the pre-IR by then: it is to go, so this step is the first to
drop.

### TB4: passes and the editor

`vir::Editor::insert` and the passes that make new instructions (not copies)
use `emit`.  Done pass by pass with the pass's PR, not as one sweep.

### TB5: the rest at the emit site (2026-12-11: done)

For what stays dynamic, a check in the untyped path: `vir::insn_add` checks
T1-T3 against the table (`insn_fits_table` in `vir/vir.cpp`: the result
type, the flags, no stray operand, each value operand of a type its kind
takes) in every build, as PLAN-robustness.md R1 asks, so a mistake fails
with the builder's stack instead of the verifier's block and index.
Target instructions (`Op::TargetFirst` and up) are not in the table and are
not checked, and nothing is checked once a limit was reached
(`vir::is_failed()`: an operand may then be the 0 a full table returned;
the function is given up anyway).  On a failure it asks the verifier's per-instruction check
(`vir::insn_check`, the rules of section 12 about one instruction) for the
rule's text and stops through `vbug`.

Cost, measured on SQLite's amalgamation (`v++ -c`, instructions:u, best of
three, against the TB2 commit; `src/scripts/vbench.py gate` needs a kernel tree
this machine lacks): the full `insn_check` on every instruction cost +3.1 %
at `-O0` and +1.9 % at `-O2`, over the 1 % budget; the table check alone
costs +0.91 % at `-O0` (3.3145 G to 3.3447 G) and +0.57 % at `-O2`, so the
table check runs always and the rest stays with `-fvir-verify`.

What it found: nothing.  The full check ran over vcc-ctests at -O0 to -O3,
cxx-run -O0123, cxx-c-suites, vcc-x86 -O0/2/3, Stockfish -O2 and the
suites and SQLite of `src/scripts/vir-failures.py` without an error; every
builder today makes instructions the table accepts (TB1 found the one
exception, asm's i16x8).

The rule "is this operand kind a value" had four private copies (vir.cpp,
if-conversion, vectorize, the pre-IR's `virbuild_operand_kind_is_value`)
besides the verifier's; it is now `vir::operand_kind_is_value` in vir.h.

## Measurements to report

- Lines in `codegen/gen/` and `frontend/cplusplus/vir-build/` before and after
  each step (the goal is fewer).
- Bugs found while converting, each with its test.
- The C++ front end's build time (`src/scripts/cmake`), since templates over
  the table cost compile time; `src/scripts/cxx-fe-bench.py` and `src/scripts/vbench.py
  gate` unchanged (the handles are `uint32_t`; no run-time cost expected).
