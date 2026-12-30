# vir: the SSA IR

The format, construction, verifier, printer, parser, interpreter and passes (`pass/`, one per file) of VIR. Depends on nothing in `frontend/`, `codegen/` or `arch/`.

`binary.cpp` writes and reads a unit as bytes, for link-time optimization; `inline.cpp` inlines C++ functions; `coroutine.cpp` makes a function that stops in the middle one that keeps what it needs in memory (Rust's `async`, `gen` and `#[coroutine]`); `register-allocation.cpp` is the allocator's driver, `register-allocation/` its parts (`state.h` is what they share) and `register-allocation-check.cpp` its checker, which runs on every compile; `interpret.cpp` is what passes are compared with.

Specification: [SPEC-vir](../../doc/SPEC-vir.md); passes and levels: [OPTIMIZATION](../../doc/OPTIMIZATION.md). Tool: `virtest`; tests: `src/test/vir*/`.
