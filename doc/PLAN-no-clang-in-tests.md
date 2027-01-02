# Plan: no test runs clang

Open steps with an issue: [#2110](https://github.com/jdahlin/vroom/issues/2110).

Goal (from the user, 2026-12-18): **no test of the test list (`vtest --tests`) or CI runs clang** (the compiler,
clang-tidy, clang-query, clang-format).  clang-tidy and clang-format run in the pre-commit hook only, which CI runs on
the changed files.  Done: the front end's files compiled alone by `v++`, lambda escapes (`-Wlambda-escape`), and
clang-tidy's checks moved to the hook (N1, N2).  Left:

## Where things stand

| Test | Used clang for | State |
|---|---|---|
| `host-portability --check` | text rules plus the `custom-win-*` clang-tidy checks | N3 |
| `cxx-mangle-unit --clang`, `cxx-sema`'s snapshot | clang as the reference | N4 (the checked-in expectations stay; only `--clang`/`snapshot` run it, by hand) |
| `dwarf`, `debug-info`, `debug-coverage`, `cxx-debug-lines`, `vlink-opts`, `vlink-dyn`, `x86-leaf-frame`, `opt-debug` | `llvm-dwarfdump`, `ld.lld`, `llvm-nm`, `llvm-objdump` (LLVM binutils, not clang) | N5, a decision |

## Steps

**N3: `host-portability`.**  `--check` keeps its text rules (no clang) as a
ctest unit; the AST rules (`custom-win-no-vla`, `-no-gnu-conditional`,
`-no-statement-expression`) move to the pre-commit hook next to cxx-lint, or
become `-Wvla`/`-Wgnu-conditional-omitted-operand`/`-Wgnu-statement-expression`
in `cplusplus-check` (v++ knows the first two as clang's diagnostics; check the
third), which is better: the whole tree then, not the staged files.

**N4: clang as a reference stays out of CI.**  `--clang` of `cxx-mangle-unit`,
`vtest snapshot ...`, `gen-spec-examples.py`'s wrapping step, `gen-*` scripts
that run clang: developer commands, never from `vtest --tests`.  Add a vtest check
(`vtest --check no-clang-in-tests`) that fails when a `vcc_test()`/`ci_test()`
body or a suite run by them names `clang`, `clang++`, `clang-tidy`,
`clang-query` or `/usr/lib/llvm-N/bin/clang*`, with the developer commands in an allowlist
file of reasons (not a baseline of known failures: a row names why that command
is developer-only).  Done when: the check runs in `vtest --check all` and fails on
a planted `clang++` in a test body (`--selftest`).

**N5: decision, LLVM binutils.**  `llvm-dwarfdump`, `ld.lld`, `llvm-nm`,
`llvm-objdump` are not clang but are other projects' tools as references.  Options:
(a) allow them (they judge vcc's output, no compiler runs); (b) replace each by
vcc's own reader (`vnm`, `vobjcopy` exist; a DWARF verifier is the large one,
PLAN-debuginfo.md D5).  Recommendation: (a) now, (b) per tool when its own reader
exists.  Needs the user's yes.

## Not in scope

Replacing clang-tidy's 90 generic checks by vcc diagnostics (`modernize-*`,
`readability-*`): the hook runs them, and a rewrite engine is a project of its
own.
