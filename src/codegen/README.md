# codegen: code generation

From a front end to VIR, and from allocated VIR to machine records. C comes as an AST through `walk/`; C++ builds VIR with `gen/`. Shared state is in `internal.cppm`; the work queue in `unit-emit.cpp`; the tables that passes made in `function-data.cpp`; the C++ and Rust front ends enter through `built-unit.cpp`; `-Wframe-larger-than=` is `frame-size-warnings.cpp`, which a target tells each frame's size.

| Path | What |
|---|---|
| [walk/](walk/) | the walker over C's AST |
| [vir/](vir/) | the walker's VIR builder (`lower-*.cpp`), the pass table, the pipeline and what both lowerings share (`lowering-driver.cpp`); the passes are in [../vir/pass/](../vir/pass/) |
| [rec/](rec/) | machine records and the clean-ups both CPUs share |
| [gen/](gen/) | `FunctionBuilder`: the library that builds VIR, used by the C++ front ends |
| [opt/](opt/) | choices the walker makes on C's AST (division by constants, unused initializers), and tail calls |
| [flow/](flow/) | control flow over machine records |

Which pass runs at which level: [OPTIMIZATION](../../doc/OPTIMIZATION.md). CPU-specific parts are in `../arch/<cpu>/codegen/`.
