# The source tree

The source is in [`src/`](https://github.com/jdahlin/vroom/tree/main/src), and its directories follow the steps from [source to program](../architecture.md). Most have a README that explains their files.

## Compiler

| Directory | Has |
|---|---|
| [`frontend/lex/`](https://github.com/jdahlin/vroom/tree/main/src/frontend/lex), [`frontend/pp/`](https://github.com/jdahlin/vroom/tree/main/src/frontend/pp) | The lexer and the preprocessor |
| [`frontend/cplusplus/`](https://github.com/jdahlin/vroom/tree/main/src/frontend/cplusplus) | C and C++: the parser, and in `sema/` the analysis |
| [`frontend/cplusplus/sema/lower/`](https://github.com/jdahlin/vroom/tree/main/src/frontend/cplusplus/sema/lower) | From C++ to VIR |
| [`frontend/cplusplus/c/`](https://github.com/jdahlin/vroom/tree/main/src/frontend/cplusplus/c) | What's only for C |
| [`frontend/rust/`](https://github.com/jdahlin/vroom/tree/main/src/frontend/rust) | Rust |
| [`codegen/`](https://github.com/jdahlin/vroom/tree/main/src/codegen) | From C to VIR, from VIR to a file, and the list of passes |
| [`vir/`](https://github.com/jdahlin/vroom/tree/main/src/vir) | VIR: the passes in `pass/`, the verifier, the interpreter, and the choice of registers |
| [`arch/x64/`](https://github.com/jdahlin/vroom/tree/main/src/arch/x64), [`arch/a64/`](https://github.com/jdahlin/vroom/tree/main/src/arch/a64), [`arch/wasm/`](https://github.com/jdahlin/vroom/tree/main/src/arch/wasm) | Everything about one kind of processor |
| [`diag/`](https://github.com/jdahlin/vroom/tree/main/src/diag) | Errors and warnings, and how they're printed |

## Assembler and linker

| Directory | Has |
|---|---|
| [`as/`](https://github.com/jdahlin/vroom/tree/main/src/as) | The assembler's syntax and directives |
| [`obj/`](https://github.com/jdahlin/vroom/tree/main/src/obj) | Object files |
| [`ld/`](https://github.com/jdahlin/vroom/tree/main/src/ld) | The linker |
| [`platform/`](https://github.com/jdahlin/vroom/tree/main/src/platform) | The file formats of Linux, macOS, Windows, and WebAssembly |

## Programs

| Directory | Has |
|---|---|
| [`bin/`](https://github.com/jdahlin/vroom/tree/main/src/bin) | A directory for each program, such as `v++`, `vbuild`, and `vtest` |
| [`command/`](https://github.com/jdahlin/vroom/tree/main/src/command) | The command line, with clang's options |
| [`vroom/`](https://github.com/jdahlin/vroom/tree/main/src/vroom) | The whole toolchain as a library |
| [`runtime/`](https://github.com/jdahlin/vroom/tree/main/src/runtime) | Code that ends up in your program |
| [`headers/`](https://github.com/jdahlin/vroom/tree/main/src/headers) | Headers for your program, such as those for vector instructions |

## Shared parts

| Directory | Has |
|---|---|
| [`include/`](https://github.com/jdahlin/vroom/tree/main/src/include) | Headers that more than one module uses, at the module's path |
| [`common/`](https://github.com/jdahlin/vroom/tree/main/src/common) | Containers, memory, and hashing |
| [`port/`](https://github.com/jdahlin/vroom/tree/main/src/port) | Files, threads, and everything else that asks the operating system |
| [`test/`](https://github.com/jdahlin/vroom/tree/main/src/test) | The tests |
| [`scripts/`](https://github.com/jdahlin/vroom/tree/main/src/scripts), [`tools/`](https://github.com/jdahlin/vroom/tree/main/src/tools) | Programs for developers |

A module may use only those below it. The parser, for example, doesn't know about the analysis, and only `port/` opens files. `vtest --check layering` makes sure of that.

[`src/README.md`](https://github.com/jdahlin/vroom/blob/main/src/README.md) goes through all modules in detail.
