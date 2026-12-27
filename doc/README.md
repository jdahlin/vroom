# Documentation

What is open is in [TODO.md](../TODO.md); the source tree is described in [src/README.md](../src/README.md).

## Building

- [BUILDING.md](BUILDING.md): CMake presets, options, tests and CI workflows

## Plans

- [PLAN-build.md](PLAN-build.md): vbuild: a Ninja replacement that knows it is compiling
- [PLAN-builtins.md](PLAN-builtins.md): Builtin coverage for C and C++
- [PLAN-cxx-emit.md](PLAN-cxx-emit.md): Plan: the unit layer of the C++ front end (steps U0-U6)
- [PLAN-cxx-parse.md](PLAN-cxx-parse.md): The C++ parser, written against the standard
- [PLAN-cxx-sema.md](PLAN-cxx-sema.md): From the C++ syntax tree to code: semantics and lowering
- [PLAN-cxx-snapshot.md](PLAN-cxx-snapshot.md): PLAN-cxx-snapshot: analysed C++ headers once per build, not once per TU
- [PLAN-cxx-spec.md](PLAN-cxx-spec.md): C++ front end written against the standard
- [PLAN-cxx-style.md](PLAN-cxx-style.md): Plan: a C++ style for vcc, the rewrites that get the tree there, and the checks that keep it there
- [PLAN-cxx-vir.md](PLAN-cxx-vir.md): Plan: the C++ front end straight to VIR (steps CV0-CV9)
- [PLAN-debuginfo.md](PLAN-debuginfo.md): Debug information: functions, types, variables
- [PLAN-diag.md](PLAN-diag.md): World-class diagnostics for vcc
- [PLAN-invariants.md](PLAN-invariants.md): Plan: invariants in the structure, not in conventions
- [PLAN-msvc-host.md](PLAN-msvc-host.md): Building vcc with MSVC (host port)
- [PLAN-msvc.md](PLAN-msvc.md): Windows x64 MSVC target and self-hosting
- [PLAN-pch.md](PLAN-pch.md): PLAN-pch: precompiled headers with clang's command line
- [PLAN-quality.md](PLAN-quality.md): Code quality: how the plan gets written
- [PLAN-release.md](PLAN-release.md): vcc 1.0: first release
- [PLAN-robustness.md](PLAN-robustness.md): Plan: a compiler that neither crashes nor miscompiles
- [PLAN-spec-examples.md](PLAN-spec-examples.md): The standard's examples as a conformance suite (steps SE0-SE8)
- [PLAN-tests.md](PLAN-tests.md): PLAN-tests: every test through CMake, none in Python
- [PLAN-vir-eh.md](PLAN-vir-eh.md): Exceptions in VIR and the back ends (steps E0-E8)
- [PLAN-vir-inline.md](PLAN-vir-inline.md): Inlining on VIR
- [PLAN-vir-passes.md](PLAN-vir-passes.md): Plan: VIR's optimizer on VIR (steps V0, P0-P10)
- [PLAN-vir-typed-build.md](PLAN-vir-typed-build.md): VIR built through typed interfaces
- [PLAN-vir.md](PLAN-vir.md): VIR (Vroom IR): the SSA level on top of the walker
- [PLAN-wasm.md](PLAN-wasm.md): WebAssembly as a target: wasm32 and wasm64, C and C++ (steps W0-W12)
- [PLAN-win64.md](PLAN-win64.md): Windows x64 as a target: MinGW-w64 (`x86_64-w64-mingw32`)
- [PLAN-x86-vir.md](PLAN-x86-vir.md): x86 intrinsics through VIR
- [PLAN-x86.md](PLAN-x86.md): x86-64 Linux as a target: a new arch in vcc

## Specifications

- [SPEC-msvc-layout.md](SPEC-msvc-layout.md): Microsoft x64 class layout: initial oracle
- [SPEC-msvc-mangling.md](SPEC-msvc-mangling.md): Microsoft x64 C++ mangling: implemented rules
- [SPEC-vir.md](SPEC-vir.md): VIR 1.0 specification

## Research

- [RESEARCH-binary-size.md](RESEARCH-binary-size.md): Why vcc's Skia is larger than clang's (2026-12-01)
- [RESEARCH-compile-server.md](RESEARCH-compile-server.md): Share frozen header layers, record every read
- [RESEARCH-cplusplus.md](RESEARCH-cplusplus.md): Research: does vroom's architecture carry to C++, and where does it fail?
- [RESEARCH-cxx-memory.md](RESEARCH-cxx-memory.md): The C++ front end's memory
- [RESEARCH-cxx-performance.md](RESEARCH-cxx-performance.md): Research: C++ for fast code in the front end, and the checks that keep it fast
- [RESEARCH-cxx-style.md](RESEARCH-cxx-style.md): Research: a C++ style guide for vcc, and the lint that enforces it
- [RESEARCH-diagnostics.md](RESEARCH-diagnostics.md): Diagnostics: state of the art and design for vcc
- [RESEARCH-frontend-folding.md](RESEARCH-frontend-folding.md): Constant folding in the front ends (research, 2026-12-07)
- [RESEARCH-one-path.md](RESEARCH-one-path.md): One path per language question: where else
- [RESEARCH-optimizer-limits.md](RESEARCH-optimizer-limits.md): GCC/LLVM optimization limits and what VIR should borrow
- [RESEARCH-preprocessor.md](RESEARCH-preprocessor.md): Preprocessor: state of the art and design for vcc (step 2.3 / 2.4)
- [RESEARCH-refactoring-tools.md](RESEARCH-refactoring-tools.md): Research: tools for the refactorings of PLAN-cxx-style.md
- [RESEARCH-regalloc.md](RESEARCH-regalloc.md): Register allocation: state of the art, and what VIR should do
- [RESEARCH-std-freestanding.md](RESEARCH-std-freestanding.md): The freestanding C++ library in vcc's own sources
- [RESEARCH-vectors.md](RESEARCH-vectors.md): Vectors in VIR: representation, allocation, and a first loop vectorizer
- [RESEARCH-vir.md](RESEARCH-vir.md): VIR: what LLVM IR got wrong, and what other compilers did instead

## Reviews and audits

- [REVIEW-cxx-codegen.md](REVIEW-cxx-codegen.md): Review: the C++ front end and code generation
- [REVIEW-vir-lowering.md](REVIEW-vir-lowering.md): Review: VIR builder, format and arm64 lowering (2026-11-12)

## Other

- [STATUS.md](STATUS.md): What vroom is and what it does today
- [DECISIONS.md](DECISIONS.md): What the owner has decided, and what is still open
- [PLAN-release.md](PLAN-release.md): Vcc 1.0: first release
- [HOWTO-project-bringup.md](HOWTO-project-bringup.md): Bringing a real project up on vcc

## Building and testing

- [BUILDING.md](BUILDING.md): Building and testing with CMake
- [TESTING.md](TESTING.md): Testing vroom
- [SEP-3.md](SEP-3.md): test collection, fixtures and recorded runs in vtest
- [PLAN-no-clang-in-tests.md](PLAN-no-clang-in-tests.md): No test runs clang
- [PLAN-build.md](PLAN-build.md): Vbuild: a Ninja replacement that knows it is compiling

## Style and quality

- [STYLE.md](STYLE.md): Style: files, names, comments
- [STYLE-sema.md](STYLE-sema.md): Style for semantic analysis
- [PLAN-layering.md](PLAN-layering.md): Modules in layers (steps LY0-LY7)
- [PLAN-invariants.md](PLAN-invariants.md): Invariants in the structure, not in conventions
- [PLAN-robustness.md](PLAN-robustness.md): A compiler that neither crashes nor miscompiles
- [RESEARCH-std-freestanding.md](RESEARCH-std-freestanding.md): The C++ library in vcc's own sources

## C++ front end

- [PLAN-cxx-spec.md](PLAN-cxx-spec.md): C++ front end: conventions
- [PLAN-cxx-parse.md](PLAN-cxx-parse.md): The C++ parser
- [PLAN-sema2.md](PLAN-sema2.md): The C++ semantic rules (`sema2/`): the design
- [PLAN-sema2-migration.md](PLAN-sema2-migration.md): How the first analysis was replaced by sema2, and what was lost
- [PLAN-sema2-constexpr.md](PLAN-sema2-constexpr.md): Sema2 constant evaluation: [expr.const]
- [PLAN-sema2-declarations.md](PLAN-sema2-declarations.md): Split DeclarationRules by ownership
- [PLAN-sema2-recovery.md](PLAN-sema2-recovery.md): Sema2 semantic recovery and poison propagation
- [PLAN-spec-examples.md](PLAN-spec-examples.md): The standard's examples as a conformance suite
- [PLAN-builtins.md](PLAN-builtins.md): Builtin coverage for C and C++
- [PLAN-cxx-prefix.md](PLAN-cxx-prefix.md): Sharing a header prefix between C++ files
- [PLAN-pch.md](PLAN-pch.md): Precompiled headers with clang's command line

## Rust front end

- [PLAN-rust.md](PLAN-rust.md): Rust front end: a first subset, then Rust's own core library (steps R0-R7)

## VIR and code generation

- [SPEC-vir.md](SPEC-vir.md): VIR 1.0 specification
- [OPTIMIZATION.md](OPTIMIZATION.md): Optimization levels
- [PLAN-vir-passes.md](PLAN-vir-passes.md): VIR's optimizer: rules for a pass, and compile time
- [PLAN-vir-inline.md](PLAN-vir-inline.md): Inlining on VIR
- [PLAN-vir-incremental-canon.md](PLAN-vir-incremental-canon.md): Incremental canon on VIR
- [PLAN-vir-typed-build.md](PLAN-vir-typed-build.md): VIR built through typed interfaces: what is left
- [PLAN-vir-alive2.md](PLAN-vir-alive2.md): VIR's passes proved with Alive2 (`virprove`, steps A0-A5)
- [PLAN-vir-eh.md](PLAN-vir-eh.md): Exceptions in VIR and the back ends
- [PLAN-x86-vir.md](PLAN-x86-vir.md): X86 intrinsics through VIR: what is left
- [CODEGEN-miscompiles.md](CODEGEN-miscompiles.md): Miscompiles: what went wrong, and what structure would have prevented it
- [PLAN-debuginfo.md](PLAN-debuginfo.md): Debug information: functions, types, variables

## Windows

- [PLAN-win64.md](PLAN-win64.md): Windows x64 as a target: MinGW-w64 (`x86_64-w64-mingw32`)
- [PLAN-msvc.md](PLAN-msvc.md): Windows x64 MSVC target and self-hosting
- [PLAN-msvc-host.md](PLAN-msvc-host.md): Building vcc with MSVC (host port)
- [SPEC-msvc-mangling.md](SPEC-msvc-mangling.md): Microsoft x64 C++ mangling: implemented rules
- [SPEC-msvc-layout.md](SPEC-msvc-layout.md): Microsoft x64 class layout

## Standards and other compilers

- [STANDARDS.md](STANDARDS.md): Standards vroom implements
- [UPSTREAM-BUGS.md](UPSTREAM-BUGS.md): Upstream compiler bugs found

## Directories

- [audit/](audit/): conformance audits, by subclause
- [diag/](diag/): the pages of `vcc --explain`
- [logos/](logos/): logos
