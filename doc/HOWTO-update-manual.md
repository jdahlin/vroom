# Updating the manual with the code

`doc/manual/` is what users read (https://vroom.readthedocs.io).  A change that a user can
see updates it in the same pull request: a new feature, a changed default or message, a
limit that is gone.  A refactoring, a speedup or a fix of a bug that no page mentions does not.
Start with `git grep -n NAME -- doc/manual README.md`: a page may already call it
missing or broken.

| Change | Pages in `doc/manual/` |
| --- | --- |
| Command-line option (`src/command/`) | its page in `options/`, a row in `options.md`; one that starts to work leaves `options/not-implemented.md` and changes `option-support.md` |
| Warning | its page in `warnings/`, a row in `warnings.md` (with the languages and targets it works in); the text for `--explain` is in `doc/diag/` |
| VIR instruction, type or rule | its group's page in `vir/instructions/` and a line in `vir/instructions.md`; other rules in `vir/`; also `doc/SPEC-vir.md` |
| Optimization pass, or a row of `pass-table.cpp` | the pass's page in `passes/` with VIR before and after, `passes.md`, and the lists in `options/optimization-level.md`; `optimization/` when a user would write code differently |
| Code generation for one CPU: a feature, processor name, intrinsic, or instructions used on their own | `processors/` |
| Calling convention, layout, name mangling, exceptions | `abi.md`; type sizes and choices the standard leaves open: `implementation-defined.md`, `platforms.md` |
| Language feature | `language-standards.md`; what GCC or clang adds (attribute, pragma, inline assembly, vector, builtin): its row in `extensions.md` or `extensions/` |
| Target system, SDK or library lookup, linking | `platforms/` |
| Assembler or linker | `assembler-linker.md`; what differs per system, `platforms/` |
| `vbuild` | `vbuild.md` |
| Environment variable that a user may set | `environment.md` |
| A stage that moves, or is new | `architecture.md` |
| A project that builds, or a known problem that is gone | `programs.md`, `problems.md` |
| Building or testing vroom itself | `development/`, next to `doc/BUILDING.md` and `doc/TESTING.md` |

- Try what you write: run the command and paste its real output.  `__has_attribute`,
  `__has_builtin` and an `[ext:NAME]` marker do not prove that something works.
- Say which of C, C++ and the targets it works for, and put what does not work yet under the
  page's limits.
- A new page needs an entry in `zensical.toml`.  The top `README.md` has its own support
  tables: change both.

[manual/README.md](manual/README.md) says how the website is made, and [STYLE-docs.md](STYLE-docs.md) how to write a page: read the second before you change one.
