# VIR built through typed interfaces: what is left

Open steps with an issue: [#2197](https://github.com/jdahlin/vroom/issues/2197).

Goal: an instruction that the verifier (`vir/verify.cpp`, SPEC-vir.md 12) would
reject cannot be written in a builder's source, wherever the source knows
enough to tell; where it cannot, the error is reported where the instruction is
made.

| Step | Status |
|---|---|
| TB0 the opcode table is `constexpr` (`include/vir/opcode-table.h`) | done |
| TB1 operand handles and the checked `vir::emit` (`include/vir/build.h`) | done |
| TB2 values typed where the type is static | half done, below |
| TB3 the walker's pre-IR | void: the pre-IR is gone |
| TB4 passes and the editor | open, below |
| TB5 `vir::insn_add` checks T1-T3 against the table in every build | done; +0.9 % instructions at `-O0`, +0.6 % at `-O2` on SQLite |

**The bar.**  A step removes a class of bug that can be shown with a test that
no longer compiles, or it cuts lines.  One that only renames `uint32_t` does not
land.

**TB2, the open half.**  `vir::emit` returns `Ref<T>` for an opcode with one
result type, and a wrong `Ref` operand does not compile
(`src/test/vir/compile-fail`).  `FunctionBuilder`'s own operations and the C++
front ends still take `codegen::Value`.  Tried and measured on 2026-12-11:
typing the address parameters as `Pointer` gave more than 200 errors in the
front end, nearly all of them addresses whose type only the C++ type knows
(loaded from memory, parameters, call results), so each would become a run-time
check that `emit` already does.  Worth another try only with a typed
`load_pointer` and one address type used everywhere.

**TB4.**  `vir::Editor::insert` and the passes that make new instructions (not
copies) use `emit`; pass by pass, with that pass's own change.
