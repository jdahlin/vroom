# Documentation

Plans, specifications, research notes and reviews. `TODO.md` is at the repository root.

## Building and testing

- [TESTING.md](TESTING.md): how to run, select and write tests (vtest, CTest, expectations, directives)
- [BUILDING.md](BUILDING.md): CMake presets, options, tests and CI workflows

## Plans

- [PLAN-build.md](PLAN-build.md): vbuild: a Ninja replacement that knows it is compiling
- [PLAN-builtins.md](PLAN-builtins.md): Builtin coverage for C and C++
- [PLAN-cxx-emit.md](PLAN-cxx-emit.md): Plan: the unit layer of the C++ front end (steps U0-U6)
- [PLAN-sema2.md](PLAN-sema2.md): Plan: the C++ semantic rules rewritten from nothing behind -fsema2 (steps S2-0..)
- [PLAN-sema2-migration.md](PLAN-sema2-migration.md): Plan: the old analysis's behaviour ported to sema2 by subsystem: inventory, differential suites, packages (M1-M11), what switching needs
- [PLAN-sema2-constexpr.md](PLAN-sema2-constexpr.md): Plan: constant evaluation in sema2, [expr.const] (steps EC0-EC7)
- [PLAN-sema2-recovery.md](PLAN-sema2-recovery.md): Plan: sema2 goes on after a refusal: recovery boundaries, failure identity and poison, the inventory of every refusal (steps SR0-SR8, a proposal)
- [PLAN-sema2-declarations.md](PLAN-sema2-declarations.md): Plan: DeclarationRules split by ownership, per-operation state on the operation (steps D0-D7)
- [PLAN-sema-handles.md](PLAN-sema-handles.md): Sema handles for parameters of more than one kind (steps H1-H5, a proposal)
- [PLAN-sema-rules.md](PLAN-sema-rules.md): Making C++ semantic analysis read like the standard (a proposal)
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
- [PLAN-preir.md](PLAN-preir.md): Plan: remove the pre-IR (steps PI0-PI4)
- [PLAN-quality.md](PLAN-quality.md): Code quality: how the plan gets written
- [PLAN-release.md](PLAN-release.md): vcc 1.0: first release
- [PLAN-robustness.md](PLAN-robustness.md): Plan: a compiler that neither crashes nor miscompiles
- [PLAN-spec-examples.md](PLAN-spec-examples.md): The standard's examples as a conformance suite (steps SE0-SE8)
- [PLAN-tests.md](PLAN-tests.md): PLAN-tests: every test through CMake, none in Python
- [SEP-3](SEP-3.md) — Native test collection, fixtures and recorded runs in vtest
- [PLAN-vir-eh.md](PLAN-vir-eh.md): Exceptions in VIR and the back ends (steps E0-E8)
- [PLAN-vir-incremental-canon.md](PLAN-vir-incremental-canon.md): Incremental canon on VIR (steps IC0-IC4, a proposal)
- [PLAN-vir-inline.md](PLAN-vir-inline.md): Inlining on VIR
- [PLAN-vir-passes.md](PLAN-vir-passes.md): Plan: VIR's optimizer on VIR (steps V0, P0-P10)
- [PLAN-vir-typed-build.md](PLAN-vir-typed-build.md): VIR built through typed interfaces
- [PLAN-vir.md](PLAN-vir.md): VIR (Vroom IR): the SSA level on top of the walker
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
- [RESEARCH-cxx-memory.md](RESEARCH-cxx-memory.md): The C++ front end's memory
- [RESEARCH-cxx-performance.md](RESEARCH-cxx-performance.md): Research: C++ for fast code in the front end, and the checks that keep it fast
- [PLAN-no-clang-in-tests.md](PLAN-no-clang-in-tests.md): Plan: no test of the test list or CI runs clang; clang-tidy only in pre-commit, steps N1-N6, what is done
- [PLAN-rust.md](PLAN-rust.md): Rust front end: a first subset, then Rust's own core library (steps R0-R7)
- [RESEARCH-cxx-style.md](RESEARCH-cxx-style.md): Research: a C++ style guide for vcc, and the lint that enforces it
- [RESEARCH-sema2-classes.md](RESEARCH-sema2-classes.md): Classes in sema2: what a port needs first (2026-12-20)
- [RESEARCH-diagnostics.md](RESEARCH-diagnostics.md): Diagnostics: state of the art and design for vcc
- [RESEARCH-frontend-folding.md](RESEARCH-frontend-folding.md): Constant folding in the front ends (research, 2026-12-07)
- [RESEARCH-one-path.md](RESEARCH-one-path.md): One path per language question: where else
- [RESEARCH-one-path-2.md](RESEARCH-one-path-2.md): One path per question, part 2: the rest of the toolchain
- [RESEARCH-optimizer-limits.md](RESEARCH-optimizer-limits.md): GCC/LLVM optimization limits and what VIR should borrow
- [RESEARCH-preprocessor.md](RESEARCH-preprocessor.md): Preprocessor: state of the art and design for vcc (step 2.3 / 2.4)
- [RESEARCH-refactoring-tools.md](RESEARCH-refactoring-tools.md): Research: tools for the refactorings of PLAN-cxx-style.md
- [RESEARCH-regalloc.md](RESEARCH-regalloc.md): Register allocation: state of the art, and what VIR should do
- [RESEARCH-std-freestanding.md](RESEARCH-std-freestanding.md): The freestanding C++ library in vcc's own sources
- [RESEARCH-vectors.md](RESEARCH-vectors.md): Vectors in VIR: representation, allocation, and a first loop vectorizer
- [RESEARCH-vir.md](RESEARCH-vir.md): VIR: what LLVM IR got wrong, and what other compilers did instead

## Reviews and audits

- [REVIEW-sema2-main.md](REVIEW-sema2-main.md): Review: sema2 on main after the one-owner refactorings (2026-12-23)
- [CODEGEN-miscompiles.md](CODEGEN-miscompiles.md): Log of miscompiles: root causes, why nothing caught them, the structure that would have
- [REVIEW-cxx-codegen.md](REVIEW-cxx-codegen.md): Review: the C++ front end and code generation
- [REVIEW-vir-lowering.md](REVIEW-vir-lowering.md): Review: VIR builder, format and arm64 lowering (2026-11-12)

## Other

- [HOWTO-project-bringup.md](HOWTO-project-bringup.md): Bringing a real project up on vcc
- [OPTIMIZATION.md](OPTIMIZATION.md): Optimization levels
- [STANDARDS.md](STANDARDS.md): Standards vroom implements
- [STYLE.md](STYLE.md): Style: files, names, comments
- [STYLE-sema.md](STYLE-sema.md): Style for semantic analysis (sema2): read before any sema2 change
- [UPSTREAM-BUGS.md](UPSTREAM-BUGS.md): Upstream compiler bugs found
- [builtins-demand.md](builtins-demand.md): Builtin demand
- [compiler-onboarding-modern-comparison.md](compiler-onboarding-modern-comparison.md): Making the first hour of C feel supported
- [compiler-onboarding.md](compiler-onboarding.md): What C beginners actually misunderstand, and what a compiler can do

## Directories

- [audit/](audit/): conformance audits, by subclause
- [diag/](diag/): `vcc --explain` pages
- [logos/](logos/): logos
- [optimizer-limits/](optimizer-limits/): probes of GCC and LLVM limits
- [quality/](quality/): code quality work
- [review/](review/): review notes

## Proposals (SEP)

- [SEP-1.md](SEP-1.md): Read-only semantic queries without an analysis argument
- [SEP-3-baseline.md](SEP-3-baseline.md): SEP-3 S0 baseline: what CTest registers
