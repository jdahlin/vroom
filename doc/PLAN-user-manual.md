# Plan: the user manual

What the website (`doc/manual/`) has to document, worked out on 2026-12-30 from the contents of the [GCC manual](https://gcc.gnu.org/onlinedocs/gcc/) and [Clang's documentation](https://clang.llvm.org/docs/). Only their outline is used, not their text. Left out: languages vroom does not have (Objective-C, OpenCL, ...), and clang's libraries and tools.

| Topic | GCC chapter | Clang page | Here | State |
| --- | --- | --- | --- | --- |
| Building and first program | (installation manual) | Getting started | `getting-started` | done |
| Options by purpose | 3.1-3.20 | Users Manual; Command line reference | `options`, `option-support` | done |
| Optimization | 3.12 | Users Manual, Controlling Code Generation | `OPTIMIZATION`, `passes` | a page per pass; the levels are written for developers (step 12) |
| Diagnostics, warnings | 3.8, 3.9 | Users Manual; Diagnostic flags | `diagnostics`, `warnings`, `diag/` | the look, 12 explanations, a page per warning |
| Language standards | 2 | C++ status | `language-standards` | done |
| Platforms, cross-compiling | 3.20 | Cross-compilation; Target-Specific Features | `platforms/`, `processors/` | a page per system and per processor |
| Headers, libraries and tools used | 3.17 | Assembling a Complete Toolchain | `platforms/` | done, per system |
| Precompiled headers | 3.22 | Users Manual | `options` | a page; no guide (step 8) |
| Known problems, reporting bugs | 15, 16 | Users Manual, Support | `problems` | done |
| Extensions: attributes, pragmas, inline assembly | 6, 8 | Language Extensions; Attributes | `extensions/` | done |
| Built-in functions, vectors | 7 | Language Extensions | `extensions/` | done |
| Implementation-defined behaviour | 4, 5 | none in one place | `implementation-defined` | done |
| Binary compatibility | 10 | MSVC compatibility | `abi` | done |
| Environment variables | 3.21 | Command line reference | `environment` | done |
| Release notes | (web site) | Release Notes | none | with the first release |
| Modules | 3.23 | Standard C++ Modules | none | when they work ([PLAN-modules.md](PLAN-modules.md)) |
| Sanitizers, coverage, profiles, LTO | 3.13, 11-14 | one page each | `option-support` says they do nothing | when they work |

vroom has two things neither manual has: `vbuild` with header sharing (`vbuild`), and the VIR format (`manual/vir/`).

## Steps

Every page follows [STYLE-docs.md](STYLE-docs.md). Take the facts from the source and from running the tools; several of the older documents are out of date.

1. **A page per option**, in `manual/options/`, with an example and its limits: done on 2026-12-30, closely related options together. A new option in `src/command/` gets a page, or a place on one, and a row in `options.md`.
2. **A page per warning**, in `manual/warnings/`: done on 2026-12-30, closely related warnings together. A warning that `v++` starts to give gets a page, or a place on one, and a row in `warnings.md`; so does one that starts to work in the other language.
3. **The pages that included parts of the top `README.md`** (`platforms`, `language-standards`, `option-support`, `vbuild`, `comparison`, `programs`): rewritten on 2026-12-30. The README keeps its own tables, so a change in support goes in both.
4. **Architecture** (`architecture`): done on 2026-12-31. It changes when a stage moves, when Linux gets vroom's own headers and `libvcc.a` by default ([PLAN-own-toolchain.md](PLAN-own-toolchain.md), OT7), and when `-flto` works on another system.
5. **VIR**: done. `manual/vir/` has the language on ten pages and the instructions on fourteen, in the order of LLVM's LangRef. `SPEC-vir.md` stays in the repository, since the code cites its sections, but is no longer on the website. A new instruction gets a section on its group's page and a line in `manual/vir/instructions.md`.
6. **A page per target**: done on 2026-12-31. `manual/platforms/` has Linux, macOS, Windows, MinGW and WebAssembly, each with how to compile and link, what has to be installed and where it comes from, the options only it has, and its limits. When a limit goes away, take it off the page. The macOS commands were not run on a Mac.
7. **A page per architecture**: done on 2026-12-31. `manual/processors/` has x86-64, arm64 and WebAssembly (both widths on one page): the names `-march=` knows, the features, what `v++` uses on its own, intrinsics, and what's accepted without effect. A new feature or processor name goes there.
8. **Precompiled headers**: a guide with a measured example, once they save time (`options/precompiled-header`).
9. **Extensions and built-in functions**: done on 2026-12-31. `manual/extensions/` has attributes, pragmas, inline assembly, vectors and built-in functions, each tried in C and C++ on x86-64 Linux. `__has_attribute` and `__has_builtin` give clang's answers, so don't fill the tables from them. When one starts to work, change its row.
10. **Implementation-defined behaviour and ABI**: done on 2026-12-31, in `manual/implementation-defined.md` and `manual/abi.md`. The sizes and layouts were compared with clang's on eight targets.
11. **Environment variables**: done on 2026-12-31, in `manual/environment.md`. The `VCC_*` ones for developers stay out.
12. **Optimization for users**: done. `manual/optimization/` explains functions, memory and loops without file names; the passes each level runs are on `options/optimization-level`, and each pass has a page in `manual/passes/` with VIR before and after. A new pass, or a changed row in `pass-table.cpp`, changes its page, `passes.md` and the lists on the level's page.
13. **The long developer documents**: done. `manual/development/` replaces `BUILDING.md`, `STATUS.md` and `STANDARDS.md` on the website, and `compared-with-clang` is split off from `architecture`. The documents themselves stay for developers; `BUILDING.md` points to the new pages.
14. **Test the examples**: issue #2256, a `vtest` mode like Python's `doctest`.
