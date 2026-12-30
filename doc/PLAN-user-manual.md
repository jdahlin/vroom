# Plan: the user manual

What the website (`doc/manual/`) has to document, worked out on 2026-12-30 from the contents of the [GCC manual](https://gcc.gnu.org/onlinedocs/gcc/) and [Clang's documentation](https://clang.llvm.org/docs/). Only their outline is used, not their text. Left out: languages vroom does not have (Objective-C, OpenCL, ...), and clang's libraries and tools.

| Topic | GCC chapter | Clang page | Here | State |
| --- | --- | --- | --- | --- |
| Building and first program | (installation manual) | Getting started | `getting-started` | done |
| Options by purpose | 3.1-3.20 | Users Manual; Command line reference | `options`, `option-support` | the common ones; the full list is step 1 |
| Optimization | 3.12 | Users Manual, Controlling Code Generation | `OPTIMIZATION` | complete, but written for developers (step 8) |
| Diagnostics, warnings | 3.8, 3.9 | Users Manual; Diagnostic flags | `diagnostics`, `diag/` | the look and 12 explanations; no list of warnings (step 2) |
| Language standards | 2 | C++ status | `language-standards` | done |
| Platforms, cross-compiling | 3.20 | Cross-compilation; Target-Specific Features | `platforms` | what works; not how to cross-compile (step 3) |
| Headers, libraries and tools used | 3.17 | Assembling a Complete Toolchain | none | step 3 |
| Precompiled headers | 3.22 | Users Manual | `options` | two options; no guide (step 4) |
| Known problems, reporting bugs | 15, 16 | Users Manual, Support | `problems` | done |
| Extensions: attributes, pragmas, inline assembly | 6, 8 | Language Extensions; Attributes | none | step 5 |
| Built-in functions, vectors | 7 | Language Extensions | none | step 5 |
| Implementation-defined behaviour | 4, 5 | none in one place | none | step 6 |
| Binary compatibility | 10 | MSVC compatibility | `comparison` | a table; step 6 |
| Environment variables | 3.21 | Command line reference | none | step 7 |
| Release notes | (web site) | Release Notes | none | with the first release |
| Modules | 3.23 | Standard C++ Modules | none | when they work ([PLAN-modules.md](PLAN-modules.md)) |
| Sanitizers, coverage, profiles, LTO | 3.13, 11-14 | one page each | `option-support` says they do nothing | when they work |

vroom has two things neither manual has: `vbuild` with header sharing (`vbuild`), and the VIR format (`SPEC-vir`).

## Steps

1. **The full option reference**, generated from the option tables in `src/command/`, so that it cannot differ from `--help`. The tables need a purpose for each row; `--help` can then be grouped too.
2. **The list of warnings** `v++` has, by group and with their defaults, generated the same way.
3. **Cross-compiling and the toolchain**: `--target`, `--sysroot`, `--gcc-toolchain`, and which headers, start files and libraries come from where.
4. **Precompiled headers**: a guide with a measured example.
5. **Extensions and built-in functions**: which of GCC's and clang's are there. `[ext:NAME]` in the C++ front end names them; C has no such list.
6. **Implementation-defined behaviour and ABI**: the choices per target. `[impl.NAME]` marks them in the C++ front end.
7. **Environment variables** that a user may set. The `VCC_*` ones for developers stay out.
8. **Optimization for users**: what each level does and which options to use, without file names; today's text moves to "Working on vroom".
