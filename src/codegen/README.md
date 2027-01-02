# codegen: code generation

From a front end to VIR, and from allocated VIR to machine records. Every front end builds its functions with `gen/`: C++ and Rust all of them first, C each when it is compiled, at `-O1` and up all first too (`codegen_functions_save`). Shared state is in `internal.cppm`; the work queue in `unit-emit.cpp`; the tables that passes made in `function-data.cpp`; the C++ and Rust front ends enter through `built-unit.cpp`; `-Wframe-larger-than=` is `frame-size-warnings.cpp`, which a target tells each frame's size.

| Path | What |
|---|---|
| [vir/](vir/) | a function's compilation through VIR (`build-attempt.cpp`), the pass table, the pipeline and what both lowerings share (`lowering-driver.cpp`), which functions call each other in a circle (`recursion-groups.cpp`), `-g` through functions kept as VIR (`debug-saved.cpp`); the passes are in [../vir/pass/](../vir/pass/) |
| [rec/](rec/) | machine records and the clean-ups both CPUs share |
| [gen/](gen/) | `FunctionBuilder`: the library that builds VIR, used by every front end; `wide-values.cpp`, `big-integers.cpp` and `builtin-code.cpp` compute what VIR has no scalar of, and the builtins that are operations; `vector-code.cpp` is the code of vectors, `atomic-code.cpp` of atomic objects; `../vir/assembly-code.cpp` is inline assembly for the front ends of C and C++ |

Which pass runs at which level: [OPTIMIZATION](../../doc/OPTIMIZATION.md). CPU-specific parts are in `../arch/<cpu>/codegen/`.
