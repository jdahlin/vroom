# vroom: agent notes

vroom is a fast C and C++ toolchain in `src/`: lexer, preprocessor, front end, code
generator, assembler and linker, behind the programs `v++`, `vasm` and `vlink`.
`vbuild` is its replacement for ninja.  What works, with numbers and gaps: `doc/STATUS.md`.

- C++ is the primary focus, C++20 and later first.  The analysis and lowering are
  `frontend/cplusplus/sema/`.
- C and C++ share one front end.  C's pass over the tokens is `frontend/cplusplus/c/`, whose
  routines are being replaced by common ones: measure SQLite in C and C++ at each
  (`doc/PLAN-c-cxx-sharing.md`).
- All code generation goes through VIR, at every level.  What VIR cannot compile is an error;
  there is no fallback.

## Read when
`doc/manual/development/` is the developer section of https://vroom.readthedocs.io.  Rules for
working on vroom are written there, once; here is only what every task needs.

| You are about to | Read |
| --- | --- |
| look for code | `src/README.md` (the tree and file map), then the module's `README.md`; update it when what it says changes |
| write code | `doc/manual/development/code.md`, and `doc/STYLE.md`; under `sema/` also `doc/STYLE-sema.md` |
| make a design choice | `doc/DECISIONS.md` (what the owner has decided); every other document: `doc/README.md` |
| change VIR or a pass | `doc/SPEC-vir.md`, `doc/OPTIMIZATION.md` |
| fix a miscompile, or redesign a part of the code generator | `doc/CODEGEN-miscompiles.md` |
| write or run tests | `doc/TESTING.md` |
| add an option, warning, pass, instruction or language feature | `doc/manual/development/changes.md`: the code, the tests and the manual's pages of each |
| build a real project | `doc/HOWTO-project-bringup.md` |
| file or fix an issue, or leave a `TODO` | `doc/manual/development/issues.md` |
| land a pull request, answer a review or look at a CI failure | `doc/manual/development/pull-requests.md` |
| write a page of the manual | `doc/STYLE-docs.md`, `doc/manual/README.md` |

## Goals and constraints (from the user)
- Every part is state of the art in performance: SIMD, parallel, minimal allocation, mmap,
  separate I/O and CPU threads.  Measure before and after performance work, and put the
  numbers in the plan.
- Clang is the reference: when behaviour is unclear, test clang on a small file before
  implementing.  But there is no clang dependency at run time: data taken from clang once is in
  generated files (`gen-ppdata.sh`).  Not reached yet: on Linux the compiler headers still
  come from an installed clang or GCC.
- **Real projects are built through vcpkg, always**: V8, Skia, SQLite and every other is a port
  in `packages/ports/`, built by `v++` and running its own tests (`vtest --tests --preset
  packages`).  No per-project build script and no hand-made tree; a project without a port
  gets one.  The Linux kernel is the exception: it keeps make,
  and a cold arm64 build that boots Debian stays a test project.
- The machine is shared: short benchmarks, `-j 6`.
- Work toward the release moves a gate of `doc/PLAN-release.md`; update its status there.

## Structure
- Code for one target CPU is in `arch/<cpu>/<component>/`, for one target OS in
  `platform/<os>/`, for the host in `port/`; host SIMD `#ifdef`s stay with their code.  The rest
  is generic.
- A module uses only the modules below it, and all I/O is in `port/` (`doc/PLAN-layering.md`).
  A parser file never includes `sema/`, and sema's directories have layers too
  (`doc/PLAN-sema.md`).  `vtest --check layering` holds both.
- A component is a C++ module (`DIR/NAME.cppm`) whose files share partitions
  (`DIR/internal.cppm`); `common` and `port` stay headers (`doc/PLAN-modules.md`).  A header
  another module includes is in `src/include/`, one for its own module beside its files.
- The C++ front end is written against the standard: cite `[label]/paragraph`.  What the
  analysis or code generation does not handle is an error that says why.
- An optimization on VIR is one file in `vir/pass/` and one row in the pass table; a new option
  for one gets a row in `src/vroom/codegen-options.cpp`.  The passes in `vir/` may meet a
  target's instructions but never interpret them; a target's own are in `arch/<cpu>/vir/`.
- Developer outputs are driver options, not separate tools: `-fcxx-dump=WHAT` (`=help` lists
  them), `-fvir-*`.
- `work/` (git-ignored) has inputs that are not ours, made by
  `src/scripts/fetch-testsuites.sh [NAME]`: the C++ standard, one file per subclause
  (`[expr.add]` is `work/spec/cxx-spec/expr/expr.add.md`), clang's and GCC's tests, the kernel.
  Never copy the standard's or the ABI's text into the tree, whose licences forbid it; a
  short, exact quote in a comment is fine.

## Code
- No container, string, stream or smart pointer of the C++ library, nothing that allocates.
  `common/` has the one of each: `vector.h`, `hash-table.h`, `buffer.h`, `block-arena.h`,
  `region.h`, `hash.h`, `bytes.h`, `leb128.h`.  Write no second one: what it lacks is added
  to it, and `vtest --check all` refuses the rest (`doc/STYLE.md`, "Library").
- Readable, modern C++ wins over the style of the code around it.  `.clang-tidy` decides the forms.
- **No new environment variables** (`vtest --check environment`).  A switch is a command-line option (vtest: `Options` in
  `src/bin/vtest/suite.h`) or a CMake cache option.
- **No new harness in Python, shell or PowerShell**, and none that is there grows.  A test is a
  case of a `vtest` suite or a self-checking program with a `vcc_test()` line in
  `src/tests.cmake`: one build, one run, never a process per test.
- **No test runs clang**, clang-tidy or clang-format; expected output is checked in.  Those two
  run in the pre-commit hook only.
- All documentation, comments and messages are in English (prompts may be in Swedish).

## Build and test
```
cd src && cmake --preset vcc && cmake --build --preset vcc   # tools in build/linux/src
build/linux/src/vtest --tests -L fast -j 6      # the fast tests; --preset NAME one group, -N lists
build/linux/src/vtest NAME [-O L] [-k PAT] [-j N] [--bless]   # one suite; vtest --help lists them
build/linux/src/vtest --check all --check       # every source check
build/linux/src/vtest --gen NAME --check        # a generated file is current
cd src && cmake --workflow --preset x86         # what one CI job runs
```

**Which checks a change needs** (CI chooses the same way):

| Changed files | Run |
| --- | --- |
| C | `vcc gcc tcc`; under `frontend/cplusplus/c/` also both `src/scripts/vcc-sema.py` runs |
| C++ | `cxx-run sema cxx-spec cxx-mangle-unit` |
| `frontend/pp/`, `frontend/lex/` | token parity with clang: `src/scripts/vcc-diff.py cmp` |
| VIR | `vir vir-shape vir-equiv` |
| Code generation | the run suites at `-O 0`, `1`, `2` and `3`, and a new test that fails without the change (`asm-shape`, `vir-shape` or a run test) |
| Diagnostics | `diag`; `doc/diag/`: `python3 src/tools/gen-explain.py`, `vtest explain` and the website |
| Assembler, linker | `vas-obj vlink-opts vlink-dyn` |
| Any source | `vtest --check all --check` |
| Documentation: `doc/`, the Markdown files at the top, `.vale.ini`, `.vale/`, `zensical.toml` | only the website and Vale: `uvx --from zensical --with-requirements doc/manual/requirements.txt zensical build --strict`, `vale sync && vale doc/manual doc/index.md doc/STYLE-docs.md` |

An `xfail` names its issue (`bug=#1825`); the fix that makes it pass removes the marker.
It is a line in the test, never a row of a list: `vtest --list-xfails [TEXT]` finds them.  No
`.tsv` files and no baselines of failures or violations (`doc/STYLE.md`, "Files"):
`vtest --check list-files` refuses them.

## Working
- A change that a user can see updates `doc/manual/` in the same pull request: a new option,
  warning, VIR instruction, pass or language feature, a changed default, a limit that is gone.
  `doc/manual/development/changes.md` says which pages.
- A miscompile fix adds an entry to `doc/CODEGEN-miscompiles.md`, with a test that was seen to
  fail without it.
- What you find and do not fix is a GitHub issue, not a Markdown file (no `TODO.md`,
  `doc/REVIEW-*.md` or notes).  A `doc/PLAN-*.md` holds the design and the steps left of larger
  work, each with its issue; when it is done, delete it and move what still matters to a README
  or a specification.
- Commit after each completed step, saying what changed and how it was verified.  Nothing under
  a `build/` directory is committed.
- CI: a fast test that needs only the checkout goes in `src/ci-tests.cmake`; a new job for pull
  requests goes in the `needs` of `required` (`.github/workflows/premerge.yml`).  Look at
  `postmerge.yml` and `macos.yml` after landing, and fix forward.
- **Only the owner decides what is merged.**  Get the pull request ready and stop there: no
  merge and no auto-merge without the owner's yes.
- Every pull request's base is main, also one on top of another's branch (say "on top of #N");
  another base only when the user asks for it.
