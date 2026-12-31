# Make a change

This page says where each kind of change goes: the code, the tests, and the pages of the manual.

A change that a user can see updates the manual in the same pull request. That means a new feature, a different default or message, or a limit that's gone. A refactoring doesn't, and neither does a speedup, or the fix of a bug that no page mentions.

Search the manual first. A page may already say that the feature is missing:

```sh
git grep -n NAME -- doc/manual README.md
```

The paths to pages start in `doc/manual/`, and those to code in `src/`.

## Command-line option

- Code: a row in `command/clang-options.h`. The feature's code reads the value from there, never from the environment.
- Tests: `vtest --tests -R driver`, and a test of what the option does.
- Manual: a page in `options/`, and a row in `options.md`. If the option did nothing until now, take it out of `options/not-implemented.md` and change `option-support.md`.

## Warning

- Code: the check goes where the mistake is seen, usually in `frontend/cplusplus/sema/rules/`, or in `frontend/cplusplus/c/` for C. `vtest --gen diagids` then updates `diag/diagnostic-ids.h`.
- Tests: `vtest diag`.
- Manual: a page in `warnings/`, and a row in `warnings.md` with the languages and targets that it works for. The text that `--explain` prints is in `doc/diag/`.

Use the name that clang has for the warning.

## Language feature

- Code: for C++, the parser is in `frontend/cplusplus/parser/`, the analysis in `frontend/cplusplus/sema/`, and the step to VIR in `sema/lower/`. For C, it's in `frontend/cplusplus/c/` and `codegen/walk/`. Cite the standard where the code follows it, as [Specifications](specifications.md) shows.
- Tests: `vtest cxx-run`, `sema`, and `cxx-spec` for C++, and `vcc`, `gcc`, and `tcc` for C.
- Manual: `language-standards.md`. For something that GCC or clang added, change its row in `extensions.md` or in a page in `extensions/`.

## VIR instruction

- Code: its name in `include/vir/vir.h`, and a row in `include/vir/opcode-table.h`. The printer, parser, and verifier then know it. Each processor's code in `arch/` has to handle it too.
- Tests: `vtest vir`, `vir-shape`, and `vir-equiv`.
- Manual: a section on the page for its group in `vir/instructions/`, and a line in `vir/instructions.md`. Change `doc/SPEC-vir.md` as well.

## Optimization pass

- Code: one file in `vir/pass/`, and a row in `codegen/vir/pass-table.cpp`. A pass for one processor goes in `arch/CPU/vir/`. An option for the pass has its row in `vroom/codegen-options.cpp`.
- Tests: `change-*.vir` and `keep-*.vir`, as in [Write a test](writing-tests.md#test-an-optimization).
- Manual: a page in `passes/` with VIR before and after, a row in `passes.md`, and the lists in `options/optimization-level.md`. If programmers should write their code in another way because of it, say so in `optimization/`.

## Code generation

- Code: `arch/CPU/`, or `codegen/` for what all processors share.
- Tests: `vtest cxx-run` and `vcc` with `-O 0`, `1`, `2`, and `3`. Add a test that fails without the change, in `asm-shape`, `vir-shape`, or as a program to run.
- Manual: `processors/`, if it's about a feature, the name of a processor, or intrinsics.

If you fix wrong code, add an entry to `doc/CODEGEN-miscompiles.md`. Read that file before you redesign a part of the code generator.

## Calls and layout

- Tests: `vtest abi`, and `cxx-mangle-unit` for names.
- Manual: `abi.md`. Sizes of types are in `platforms.md` and `implementation-defined.md`.

## Other changes

| Change | Tests | Manual |
| --- | --- | --- |
| Preprocessor or lexer | `src/scripts/vcc-diff.py cmp`, which compares the tokens with clang's | `extensions.md`, for a new directive |
| Assembler | `vas-obj` | `assembler-linker.md` |
| Linker | `vlink-opts`, `vlink-dyn` | `assembler-linker.md`, and `platforms/` for one system |
| Target system, or how libraries are found | the tests that you can run there | `platforms/` |
| `vbuild` | the suites whose names start with `vbuild` | `vbuild.md` |
| Environment variable for users | a test that sets it | `environment.md` |
| A stage that moves, or a new one | all that use it | `architecture.md` |
| A project that builds now, or a known problem that's gone | the project's own | `programs.md`, `problems.md` |

## What to write

Try everything that you write down, and paste the real output. `__has_attribute` and `__has_builtin` give clang's answers, so they don't prove that something works.

Say whether it works in C, in C++, and on which targets. What doesn't work yet goes last on the page.

A new page needs an entry in `zensical.toml`. The `README.md` at the top has tables of its own, so change those too. [`STYLE-docs.md`](https://github.com/jdahlin/vroom/blob/main/doc/STYLE-docs.md) says how to write.
