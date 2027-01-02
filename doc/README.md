# Documentation

What is open is in the [GitHub issues](https://github.com/jdahlin/vroom/issues); the source tree is described in [src/README.md](../src/README.md).

## Start here

- [STATUS.md](STATUS.md): What vroom is and what it does today
- [DECISIONS.md](DECISIONS.md): What the owner has decided, and what is still open
- [PLAN-release.md](PLAN-release.md): Vcc 1.0: first release
- [HOWTO-project-bringup.md](HOWTO-project-bringup.md): Bringing a real project up on vcc

## Building and testing

- [BUILDING.md](BUILDING.md): Building and testing with CMake
- [TESTING.md](TESTING.md): Testing vroom
- [manual/development/](manual/development/index.md): how to change vroom: code, issues, pull requests and CI
- [SEP-3.md](SEP-3.md): test collection, fixtures and recorded runs in vtest
- [PLAN-no-clang-in-tests.md](PLAN-no-clang-in-tests.md): No test runs clang
- [PLAN-build.md](PLAN-build.md): Vbuild: a Ninja replacement that knows it is compiling

## Style and quality

- [STYLE.md](STYLE.md): Style: files, names, comments
- [STYLE-docs.md](STYLE-docs.md): Style for the manual, and how Vale checks it
- [STYLE-sema.md](STYLE-sema.md): Style for semantic analysis
- [PLAN-layering.md](PLAN-layering.md): Modules in layers (steps LY0-LY7)
- [PLAN-invariants.md](PLAN-invariants.md): Invariants in the structure, not in conventions
- [PLAN-robustness.md](PLAN-robustness.md): A compiler that neither crashes nor miscompiles
- [RESEARCH-std-freestanding.md](RESEARCH-std-freestanding.md): The C++ library in vcc's own sources

## C++ front end

- [PLAN-cxx-spec.md](PLAN-cxx-spec.md): C++ front end: conventions
- [PLAN-cxx-parse.md](PLAN-cxx-parse.md): The C++ parser
- [PLAN-sema.md](PLAN-sema.md): The C++ semantic rules (`sema/`): the design
- [PLAN-sema-migration.md](PLAN-sema-migration.md): How the first analysis was replaced by sema, and what was lost
- [PLAN-sema-constexpr.md](PLAN-sema-constexpr.md): Sema constant evaluation: [expr.const]
- [PLAN-sema-declarations.md](PLAN-sema-declarations.md): Split DeclarationRules by ownership
- [PLAN-sema-recovery.md](PLAN-sema-recovery.md): Sema semantic recovery and poison propagation
- [PLAN-spec-examples.md](PLAN-spec-examples.md): The standard's examples as a conformance suite
- [PLAN-builtins.md](PLAN-builtins.md): Builtin coverage for C and C++
- [PLAN-c-cxx-sharing.md](PLAN-c-cxx-sharing.md): One front end for C and C++
- [PLAN-c-lowering.md](PLAN-c-lowering.md): C's code through the library that C++ uses (pieces L0-L10)
- [PLAN-cxx-prefix.md](PLAN-cxx-prefix.md): Sharing a header prefix between C++ files
- [RESEARCH-header-sharing.md](RESEARCH-header-sharing.md): Sharing header work between C++ files: every attempt, and the next one
- [PLAN-header-sharing.md](PLAN-header-sharing.md): Header sharing on sema (steps HS0-HS6)
- [PLAN-pch.md](PLAN-pch.md): Precompiled headers with clang's command line
- [PLAN-modules.md](PLAN-modules.md): C++20 modules: in v++, then for vcc's own components (steps MO1-MO9)

## Rust front end

- [PLAN-rust.md](PLAN-rust.md): Rust front end: a first subset, then Rust's own core library (steps R0-R7)

## VIR and code generation

- [SPEC-vir.md](SPEC-vir.md): VIR 1.0 specification
- [OPTIMIZATION.md](OPTIMIZATION.md): Optimization levels
- [PLAN-codegen-architecture.md](PLAN-codegen-architecture.md): Code generation: fewer, more general mechanisms, and large C++ programs (steps CA0-CA8)
- [PLAN-codegen-rewrite.md](PLAN-codegen-rewrite.md): Proposed: a new representation, pass order and machine layer, between the builder and the object writers (steps N0-N7)
- [PLAN-vir-passes.md](PLAN-vir-passes.md): VIR's optimizer: rules for a pass, and compile time
- [PLAN-vir-inline.md](PLAN-vir-inline.md): Inlining on VIR
- [PLAN-lto.md](PLAN-lto.md): Link-time optimization (steps L0-L8)
- [PLAN-vir-incremental-canon.md](PLAN-vir-incremental-canon.md): Incremental canon on VIR
- [PLAN-vir-typed-build.md](PLAN-vir-typed-build.md): VIR built through typed interfaces: what is left
- [PLAN-vir-alive2.md](PLAN-vir-alive2.md): VIR's passes proved with Alive2 (`virprove`, steps A0-A5)
- [PLAN-vir-eh.md](PLAN-vir-eh.md): Exceptions in VIR and the back ends
- [PLAN-x86-vir.md](PLAN-x86-vir.md): X86 intrinsics through VIR: what is left
- [CODEGEN-miscompiles.md](CODEGEN-miscompiles.md): Miscompiles: what went wrong, and what structure would have prevented it
- [PLAN-own-toolchain.md](PLAN-own-toolchain.md): No GCC and no clang on the machine: headers, startup, helpers, unwinder (steps OT0-OT8)
- [PLAN-std-library.md](PLAN-std-library.md): A C++ standard library of our own, made to compile fast
- [PLAN-debuginfo.md](PLAN-debuginfo.md): Debug information: functions, types, variables

## Windows

- [PLAN-wasm.md](PLAN-wasm.md): WebAssembly as a target: wasm32 and wasm64, C and C++ (steps W0-W12)
- [PLAN-win64.md](PLAN-win64.md): Windows x64 as a target: MinGW-w64 (`x86_64-w64-mingw32`)
- [PLAN-msvc.md](PLAN-msvc.md): Windows x64 MSVC target and self-hosting
- [PLAN-win-arm64.md](PLAN-win-arm64.md): Windows on arm64 (`aarch64-pc-windows-msvc`): the ABI, exceptions, what is left
- [PLAN-msvc-host.md](PLAN-msvc-host.md): Building vcc with MSVC (host port)
- [SPEC-wasm-linker.md](SPEC-wasm-linker.md): what the WebAssembly linker does, from public sources and wasm-ld's observed behaviour
- [SPEC-msvc-mangling.md](SPEC-msvc-mangling.md): Microsoft x64 C++ mangling: implemented rules
- [SPEC-msvc-layout.md](SPEC-msvc-layout.md): Microsoft x64 class layout

## Standards and other compilers

- [PLAN-user-manual.md](PLAN-user-manual.md): what the website documents and lacks, next to the GCC and Clang manuals
- [STANDARDS.md](STANDARDS.md): Standards vroom implements
- [UPSTREAM-BUGS.md](UPSTREAM-BUGS.md): Upstream compiler bugs found

## Directories

- [manual/](manual/README.md): the documentation website, made from these files with Zensical
- [audit/](audit/): conformance audits, by subclause
- [diag/](diag/): the pages of `vcc --explain`
- [logos/](logos/): logos
