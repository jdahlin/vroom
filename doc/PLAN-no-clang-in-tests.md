# Plan: no test runs clang

Goal (from the user, 2026-12-18): **no test of the test list (`vtest --tests`) or CI invokes clang** (the
compiler, clang-tidy, clang-query, clang-format).  clang-tidy and clang-format
stay in the **pre-commit hook** only, which CI runs on the changed files; a
style rule is not a separate unit test.  What was done and what is left:

## Where things stand

| Test | Used clang for | State |
|---|---|---|
| `cxx-files-alone` (`cplusplus-check`) | `clang++ -fsyntax-only` per front-end file | **done**: `v++ -c` with `-Wold-style-cast -Wlambda-escape -Wglobal-constructors -Wexit-time-destructors -Werror` (`49e25f56da`) |
| `cxx-lambda-escape`, `cxx-lambda-escape-cases` | clang-query | **done**: `-Wlambda-escape` in vcc (`21aaa2f529`) |
| `cxx-lint` | clang-tidy (`.clang-tidy`, 90 checks, 21-file baseline) | **done** (N1): pre-commit hook only |
| `cxx-mangler-views`, `cxx-sema-views` (`cxx-casts` needs no clang and stays) | clang-tidy custom checks (`syntax-audit`) | **done** (N2): hook `syntax-audit` |
| `host-portability --check` | text rules plus the `custom-win-*` clang-tidy checks | N3 |
| `cxx-mangle-unit --clang`, `cxx-sema`'s snapshot | clang as the reference | N4 (the checked-in expectations stay; only `--clang`/`snapshot` run it, by hand) |
| `dwarf`, `debug-info`, `debug-coverage`, `cxx-debug-lines`, `vlink-opts`, `vlink-dyn`, `x86-leaf-frame`, `opt-debug` | `llvm-dwarfdump`, `ld.lld`, `llvm-nm`, `llvm-objdump` (LLVM binutils, not clang) | N5, a decision |

## Steps

**N1 (done): `cxx-lint` leaves ctest and CI.**  The `ci_test(generic cxx-lint ...)`
line and its `heavy` entry are gone; the pre-commit hook `cxx-lint` stays and is
the only runner.  CI runs it in the `format-lint` job of `x86.yml`
(`x86 / debian13-clang23-format-lint`): one job for clang-format and every
other hook on the changed files (`pre-commit run --from-ref BASE --to-ref HEAD`),
after the build job, so `vtest` and `compile_commands.json` are there; the text
scans run on all files.  The old premerge `format` job is gone: **branch
protection's required checks change** (drop `format`, add the new name).  The
hook lints the staged `.cpp` files; a header is read through them (`vtest check
lint FILE.h` runs nothing).

**N2 (done): the `syntax-audit` views leave ctest, go to pre-commit (`cxx-casts` stays: no clang).**  Same move for
`cxx-casts`, `cxx-mangler-views`, `cxx-sema-views`: one hook `syntax-audit` on
`src/frontend/cplusplus/**.cpp` (staged files only; `--casts` for the cast
comments).  Where a rule is a plain question of the front end's own tree (an
element's `index()` as a condition, a view stored in a field), try a vcc
diagnostic first, as for lambda-escape (`-Wsyntax-views`), so `cplusplus-check`
carries it and the hook shrinks.  Done when: no `check syntax-audit` in
`ci-tests.cmake`; `vtest --check syntax-audit --selftest` stays by hand.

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
`clang-query` or `$LLVM/bin/clang*`, with the developer commands in an allowlist
file of reasons (not a baseline of known failures: a row names why that command
is developer-only).  Done when: the check runs in `vtest --check all` and fails on
a planted `clang++` in a test body (`--selftest`).

**N5: decision, LLVM binutils.**  `llvm-dwarfdump`, `ld.lld`, `llvm-nm`,
`llvm-objdump` are not clang but are other projects' tools as references.  Options:
(a) allow them (they judge vcc's output, no compiler runs); (b) replace each by
vcc's own reader (`vnm`, `vobjcopy` exist; a DWARF verifier is the large one,
PLAN-debuginfo.md D5).  Recommendation: (a) now, (b) per tool when its own reader
exists.  Needs the user's yes.

**N6: measure.**  `vtest --tests -L fast` before and after; record in this
file: CI wall time of the `generic` job (cxx-lint was ~60 s, cxx-lambda-escape
~128 s, cxx-files-alone ~116 s under load; the last two are now one 13 s target).

## Not in scope

Replacing clang-tidy's 90 generic checks by vcc diagnostics (`modernize-*`,
`readability-*`): the hook runs them, and a rewrite engine is a project of its
own (`RESEARCH-refactoring-tools.md`).
