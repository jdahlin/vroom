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
| Options | One option table per tool, read by the parser, the capability list and `--help`.  An unknown option is an error, as clang's | not reached: `v++` accepts an unknown `-f`, `-W` or `--` option without a message.  See "Open contradictions" |
| Environment variables | Product settings become options that travel with the job; finished experiments are deleted | about 100 calls of `getenv` are left; no new ones |
| Passes | One pass per file and a named table that can time, disable and verify each | done for VIR |
| Target tables | One table per CPU for its operations (operands, flags, text, encoding), read by passes, printer and encoder | `src/arch/*/codegen` |
| Names | `module_noun_verb` in full words for functions of the older modules | [STYLE.md](STYLE.md) |

## Code generation

| Date | Decision | Today |
|---|---|---|
| 2026-11-13 | VIR for everything; no direct emitter | done |
| 2026-11-13 | Compiled programs: at most **1.05 times clang -O2** on SQLite's `speedtest1` (x86-64) | open: last recorded 1.094 to 1.096 (2026-11-13), not measured since VIR became the only path |
| 2026-12-08 | C++ goes straight to VIR through a shared library, `src/codegen/gen/`, at every level; locals are slots that VIR promotes | done (`emit/`, `vir-build/`, `sema2/lower/`) |
| 2026-12-08 | C's walker is rewritten onto the same library directly after that | **not started**: C still goes through `codegen/walk` and `codegen/vir/lower-*.cpp`, 24,000 to 27,000 lines, against a guess of 8,000 to 11,000 for a new one.  It would also give C and C++ the same code for `a / 7` and for `switch` (TODO.md, R24-60) |
| 2026-12-08 | C++ exceptions on MinGW through SEH are out of scope | holds |

## The release

[PLAN-release.md](PLAN-release.md) has the decisions of 2026-11-09 and the gates.

## Open contradictions

- **Unknown options.**  2026-11-09, for the release: a warning, not an error, so that
  `CC=vcc` gets through every `configure`.  2026-11-13, for the code: an error, as
  clang's.  The code does neither: it says nothing for most of them.  (clang: an error
  for an unknown `-f` or `--` option, a warning for `-W`.)
