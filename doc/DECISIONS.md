# Decisions

What the project's owner has decided, where the decision still binds and is not already
a rule in [AGENTS.md](../AGENTS.md).  A plan that is finished is deleted; its decisions
move here.  Change a row only when the owner changes the decision.

## Code (2026-11-13)

| Topic | Decision | Today |
|---|---|---|
| Main goal of the code | Readable by a newcomer: one job per file, names that say the job, a comment on every module.  Less duplication and more speed follow from that, they do not lead it | [STYLE.md](STYLE.md) |
| Targets | One binary compiles for every target, as clang.  The target is data chosen at run time; host code never decides target behaviour | holds |
| Linker | One linker core with output formats, not three linkers | partly: the ELF and Mach-O linkers share the entry, the file and archive readers and the diagnostics; the PE linker came later.  Symbol resolution, layout and writing are per format.  Two questions were left to the owner: whether resolution must be one (Mach-O would have to follow lld's rules), and whether files are written in place (ELF) or renamed into place (Mach-O) |
| Errors | Bad input, limits and memory end one job with a diagnostic, never the process that runs several; `abort` only for an internal inconsistency, through one macro | [PLAN-robustness.md](PLAN-robustness.md) |
| Diagnostics | A module of its own below the preprocessor, behind a small source-map interface; the assembler, linker and driver report through it and keep the wording of llvm-mc and lld | partly: `src/diag/` is a module below the preprocessor (`diag::SourceMap`); the assembler, linker and driver do not use it yet (#2155) |
| Options | One option table per tool, read by the parser, the capability list and `--help`.  An unknown option is an error, as clang's | `v++` refuses what clang refuses (`command/`: a row for each option it takes); one that clang takes and vcc does nothing for is warned about (`command/clang-unimplemented.h`), or refused |
| Environment variables | Product settings become options that travel with the job; test aids go in one registry read from the job's environment; finished experiments are deleted | no registry (#2062); about 100 calls of `getenv` are left; no new ones |
| Passes | One pass per file and a named table that can time, disable and verify each; joining walks comes later, from the timings per pass | done for VIR; no walks joined |
| Proof of a change | Byte-identical output is the proof as long as nothing better exists, not a goal for ever.  A step that changes output says so and is validated another way | holds |
| Target tables | One table per CPU for its operations (operands, flags, text, encoding), read by passes, printer and encoder | partly: arm64 still expands pseudo-instructions in the printer and in the encoder (#2154) |
| Names | `module_noun_verb` in full words for functions of the older modules | [STYLE.md](STYLE.md) |

## Code generation

| Date | Decision | Today |
|---|---|---|
| 2026-11-13 | VIR for everything; no direct emitter | done |
| 2026-11-13 | VIR may cost 2 to 3% of compile time | said of the move to VIR.  The passes added since cost more: [PLAN-vir-passes.md](PLAN-vir-passes.md) has the numbers.  Whether it still binds is open |
| 2026-11-13 | Compiled programs: at most **1.05 times clang -O2** on SQLite's `speedtest1` (x86-64) | open: last recorded 1.094 to 1.096 (2026-11-13), not measured since VIR became the only path |
| 2026-12-08 | C++ goes straight to VIR through a shared library, `src/codegen/gen/`, at every level; locals are slots that VIR promotes | done (`emit/`, `vir-build/`, `sema/lower/`) |
| 2026-12-08 | C's walker is rewritten onto the same library directly after that | **planned** ([PLAN-c-lowering.md](PLAN-c-lowering.md)), nothing written: C still goes through `codegen/walk` and `codegen/vir/lower-*.cpp`, 24,000 to 27,000 lines, against a guess of 8,000 to 11,000 for a new one.  It would also give C and C++ the same code for `a / 7` and for `switch` (#2158) |
| 2026-12-08 | C++ exceptions on MinGW through SEH are out of scope | holds |
| 2026-12-30 | One front end for C and C++: the old C code goes into `frontend/cplusplus`, is adopted, adjusted or replaced by common routines, with SQLite measured at each replacement | started: [PLAN-c-cxx-sharing.md](PLAN-c-cxx-sharing.md) |
| 2026-12-29 | Link-time optimization, as good as gcc's, clang's and MSVC's; CPython is the first program | started: [PLAN-lto.md](PLAN-lto.md) |

## The C++ standard library

| Date | Decision | Today |
|---|---|---|
| 2027-01-01 | Our own headers are to replace libc++'s, made to compile fast.  They follow the standard strictly and use every freedom it leaves for speed; common things may move into the compiler as extensions | planned: [PLAN-std-library.md](PLAN-std-library.md) |
| 2027-01-01 | The library has its own binary interface, not libc++'s: a C++ library with `std` types in its interface has to be built with ours | planned |

## Rules from finished plans

Written in plans that were followed; the plans do not say who set them.

- **C++** (2026-11): the standard decides what a program means, the Itanium ABI its bytes, and clang answers narrow
  questions about both.  What is not written yet is an error that names the paragraph, never a silent wrong answer.
- **Diagnostics** (2026-11-09): what tools read is fixed: the first line `file:line:col: level: text [-Wflag]`, clang's `-W`
  names and groups, and the exit status.  Clang is the floor, not the answer key: the same error at the same place or a
  better one, while text, snippets, notes and fix-its may be better.
- **Fix-its**: one sits on the error only when it is the only obvious one; others go on notes, the safest first.  `--fix`
  applies only those that are safe for a machine.

## The release

[PLAN-release.md](PLAN-release.md) has the decisions of 2026-11-09 and the gates.

## Open contradictions

- **Unknown options.**  2026-11-09, for the release: a warning, not an error, so that
  `CC=vcc` gets through every `configure`.  2026-11-13, for the code: an error, as
  clang's.  Since 2026-12-29 the code does the second: an error for an unknown `-f` or
  `--` option, a warning for `-W`; a `configure` that asks whether an option is taken
  gets clang's answer.

## Open questions

- Whether one large file gets more than one code generation thread by default.  Today it is one, more only with
  `--codegen-threads`; eight threads made code generation of a large file 6.6 times faster when it was measured (November).
- Whether to buy a commercial conformance suite; only if 1.0 is to claim conformance formally.
