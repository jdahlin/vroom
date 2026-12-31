# The source tree

The source is in [`src/`](https://github.com/jdahlin/vroom/tree/main/src), and its directories follow the steps from [source to program](../architecture.md). Most have a README that explains their files.

## Compiler

| Directory | Has |
|---|---|
| `frontend/lex/`, `frontend/pp/` | The lexer and the preprocessor |
| `frontend/cplusplus/` | C and C++: the parser, and in `sema/` the analysis |
| `frontend/cplusplus/sema/lower/` | From C++ to VIR |
| `frontend/cplusplus/c/` | What's only for C |
| `frontend/rust/` | Rust |
| `codegen/` | From C to VIR, from VIR to a file, and the list of passes |
| `vir/` | VIR: the passes in `pass/`, the verifier, the interpreter, and the choice of registers |
| `arch/x64/`, `arch/a64/`, `arch/wasm/` | Everything about one kind of processor |
| `diag/` | Errors and warnings, and how they're printed |

## Assembler and linker

| Directory | Has |
|---|---|
| `as/` | The assembler's syntax and directives |
| `obj/` | Object files |
| `ld/` | The linker |
| `platform/` | The file formats of Linux, macOS, Windows, and WebAssembly |

## Programs

| Directory | Has |
|---|---|
| `bin/` | A directory for each program, such as `v++`, `vbuild`, and `vtest` |
| `command/` | The command line, with clang's options |
| `vroom/` | The whole toolchain as a library |
| `runtime/` | Code that ends up in your program |
| `headers/` | Headers for your program, such as those for vector instructions |

## Shared parts

| Directory | Has |
|---|---|
| `include/` | Headers that more than one module uses, at the module's path |
| `common/` | Containers, memory, and hashing |
| `port/` | Files, threads, and everything else that asks the operating system |
| `test/` | The tests |
| `scripts/`, `tools/` | Programs for developers |

A module may use only those below it. The parser, for example, doesn't know about the analysis, and only `port/` opens files. `vtest --check layering` makes sure of that.

[`src/README.md`](https://github.com/jdahlin/vroom/blob/main/src/README.md) goes through all modules in detail.
