# src: the toolchain

The sources of vcc, vas, vld and their tools, built with CMake and Ninja (`CMakePresets.json`; tree `build/linux/src/`):

```bash
cd src && cmake --preset vcc && cmake --build --preset vcc
```

Presets, options and tests: [doc/BUILDING.md](../doc/BUILDING.md).

The layout follows PostgreSQL's: generic code in the component directories, code for one target CPU in `arch/<cpu>/<component>/`, for one target OS in `platform/<os>/`.

| Path | What |
|---|---|
| [frontend/](frontend/) | lexer, preprocessor, C and C++ front ends |
| [codegen/](codegen/) | code generation from the AST |
| [vir/](vir/) | VIR, the SSA IR every optimization level goes through |
| [arch/](arch/) | per-CPU assembler, lowering, linker parts |
| [as/](as/) | GNU as syntax |
| [obj/](obj/) | in-memory object and layout |
| [ld/](ld/) | the linker |
| [platform/](platform/) | ELF, Mach-O, COFF/PE |
| [driver/](driver/) | one compile job from a clang command line |
| [diag/](diag/) | diagnostics |
| [common/](common/) | shared data structures |
| [port/](port/) | host-dependent code |
| [include/](include/) | headers shared between modules |
| [headers/](headers/) | vcc's own compiler headers |
| [runtime/](runtime/) | run-time support library for Windows x64 |
| [bin/](bin/) | each program's `main` |
| [tools/](tools/) | generators of checked-in source |
| [scripts/](scripts/) | harnesses, benchmarks and build environments |
| [test/](test/) | test inputs |
| [third_party/](third_party/) | vendored data the build reads |

[AGENTS.md](../AGENTS.md) has the full per-file map.
