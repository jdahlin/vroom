# vroom: agent notes

vroom is a fast C and C++ toolchain in `src/`: lexer, preprocessor, front ends, code
generator, assembler and linker, behind the programs `v++`, `vasm` and `vlink`.
`vbuild` replaces ninja and compiles in its own process.  There is no server; a
compile server may come back on `vbuild`.

**What is implemented, with numbers and gaps: `doc/STATUS.md`.**  In short:
- The C++ front end is the primary focus.  Its semantic analysis and lowering are
  `frontend/cplusplus/sema/`, written for C++20 and later; older editions work less well.
- There is one front end for C and C++.  C's one pass over the tokens is
  `frontend/cplusplus/c/`, the old C front end's code, whose routines are being replaced
  by common ones: measure SQLite in C and C++ at each (`doc/PLAN-c-cxx-sharing.md`).
- All code generation goes through VIR, at every level; what VIR cannot compile is an
  error, there is no fallback.

## Goals and constraints (from the user)
- A fast C/C++ toolchain; every part state of the art in performance (SIMD,
  parallel, minimal allocation, mmap, separate I/O and CPU threads).
- No clang dependency at run time.  Data taken from clang once (capability
  tables, predefined macros, `__has_*` answers) lives in generated files
  (`src/frontend/pp/ppdata*.h`, `src/include/frontend/pp/predef-data*.h` via `gen-ppdata.sh`).  Not reached yet: on Linux
  the compiler headers still come from an installed clang or GCC.
- **Real projects are built through vcpkg, always.**  V8, Skia, PostgreSQL, SQLite,
  Stockfish, OpenTTD and every other project is a port in `packages/ports/`, built by
  `v++` and running its own tests: `vtest --tests --preset packages`.  Write no
  per-project build script and no hand-made tree; a project without a port gets one
  (`doc/HOWTO-project-bringup.md`).
- The Linux kernel is the exception: do not replace make (kbuild).  A cold arm64
  kernel build that boots Debian stays one of the test projects.  For Ninja-generated builds `vbuild` replaces ninja (`doc/PLAN-build.md`).
- The machine is shared: keep benchmarks short and use `-j 6`.
- Work toward the release moves a gate of `doc/PLAN-release.md`; update its status there.

## Where things are
- `src/README.md`: the tree, module by module, with a file map.  Each module has a
  `README.md`; update it when what it says changes.
- `doc/README.md`: every document, by kind.  The ones to know:
  `STATUS.md` (what exists), `DECISIONS.md` (what the owner has decided),
  `PLAN-release.md` (the goal and its gates),
  `STYLE.md` and `STYLE-sema.md` (how code is written; the second before any change
  under `sema/`), `TESTING.md`, `BUILDING.md`, `OPTIMIZATION.md` (levels, passes,
  `-f` options), `SPEC-vir.md` (the VIR format), `STANDARDS.md` (what we follow and
  how code cites it), `PLAN-sema-migration.md` (where the rewrite stands).
- GitHub issues: open defects and missing features ("Issues" below).
- A plan holds the design and the steps left, each with its issue.  When a step
  is done, update its status; when a plan is done, delete it and move what still matters to
  the module's README, a specification or an issue.  Git history keeps the rest.
- `packages/`: the vcpkg manifest, overlay ports and triplets.
- `work/` (git-ignored): inputs that are not ours.  `work/spec/` is the C++ standard as
  one Markdown file per subclause (`[expr.add]` is `cxx-spec/expr/expr.add.md`), the
  Itanium ABI's index and the examples made into tests; `work/testsuites/` clang's and
  GCC's tests; `work/linux` the kernel.  `src/scripts/fetch-testsuites.sh [NAME]` makes
  them.  Never copy the standard's or the ABI's text into the tree: neither licence
  allows it; a short, exact quote in a comment is fine.

## Structure rules
- Generic code is in the component directories, code for one target CPU in
  `arch/<cpu>/<component>/`, code for one target OS in `platform/<os>/`.  Host-specific
  code is in `port/`; host SIMD `#ifdef`s stay with their code.
- A header another module includes is in `src/include/` at the module's path; one that
  only its own module uses stays beside its files.
- A module uses only the modules below it, and all I/O is in `port/`, none in `common/`
  (`vtest --check layering`; the table is in `doc/PLAN-layering.md`).
- Every file compiles alone.  A component is a C++ module (`DIR/NAME.cppm`) whose files share partitions
  (`DIR/internal.cppm`); `common` and `port` stay headers (`doc/PLAN-modules.md`).
- C++ parsing and analysis are separate: a parser file never includes `sema/`
  (`vtest --check layering`).  sema's directories include only the layers below
  them (`doc/PLAN-sema.md`, "Layers").
- The C++ front end is written against the standard: cite `[label]/paragraph`.  What the
  analysis or code generation does not handle is an error that says why.
- Developer outputs are driver options, not separate tools: `v++ -x c++ -fsyntax-only
  -fcxx-dump=WHAT FILE` (`-fcxx-dump=help` lists them), `-fvir-*` for VIR.
- An optimization on VIR is one file in `vir/pass/` and one row in the pass table.  No
  environment variable selects an optimization; a new option gets a row in
  `src/vroom/codegen-options.cpp` and a line in `doc/OPTIMIZATION.md`.
- The passes in `vir/` may meet a target's instructions but never interpret them; a
  target's own passes are in `arch/<cpu>/vir/`.

## Build and test
How to run, select and write tests, every suite and the scripts that are left:
`doc/TESTING.md`.  Presets and options: `doc/BUILDING.md`.
```
cd src && cmake --preset vcc && cmake --build --preset vcc   # tools in build/linux/src
build/linux/src/vtest --tests -L fast -j 6      # the fast tests; --preset NAME one group, -N lists
build/linux/src/vtest NAME [-O L] [-k PAT] [-j N] [--bless]   # one suite; vtest --help lists them
build/linux/src/vtest --check all --check       # every source check
build/linux/src/vtest --gen NAME --check        # a generated file is current
cd src && cmake --workflow --preset x86         # what one CI job runs
```
- Run the suites a change touches: C `vcc gcc tcc`, C++ `cxx-run sema
  cxx-spec cxx-mangle-unit`, VIR `vir vir-shape vir-equiv`,
  diagnostics `diag`, assembler and linker `vas-obj vlink-opts vlink-dyn`.
- A change to code generation runs at `-O 0`, `1`, `2` and `3`, and gets a test that
  fails without it (`asm-shape`, `vir-shape` or a run test).
- A change to `frontend/pp/` or `frontend/lex/` is done when token parity with clang is
  green (`src/scripts/vcc-diff.py cmp`), one to `frontend/cplusplus/c/` when both
  `src/scripts/vcc-sema.py` runs are.
- An `xfail` names its issue (`bug=#1825`); the fix that makes it pass removes the marker.

**Which checks a change needs** (CI chooses the same way, `premerge.yml`'s job `changes`):

| Changed files | Run |
| --- | --- |
| Documentation: `doc/`, the Markdown files at the top, `.vale.ini`, `.vale/`, `zensical.toml`, `.readthedocs.yaml` | the website's build: `uvx --from zensical --with-requirements doc/manual/requirements.txt zensical build --strict`, and Vale on the manual: `vale sync && vale doc/manual doc/index.md doc/STYLE-docs.md`.  Look at the changed pages with `zensical serve` when more than words changed |
| `doc/diag/` | the website's build, `python3 src/tools/gen-explain.py`, and `vtest explain`: the compiler has these pages in it |
| Everything else | the source checks: `vtest --check all --check` and the suites above |

A change to both needs both.  `doc/manual/README.md` says how the website is made, and `doc/STYLE-docs.md` how to write it: read it before you write or change a page of the manual.

## Update the manual with the code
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

## CI and merging

Install the local formatting hook with `pre-commit install` after installing
the Python package `pre-commit`. The hook formats staged vcc C sources and
headers using the pinned clang-format version. Review and stage any formatting
edits before retrying the commit. CI runs the same hook on changed files
before promotion. Exclusions live in `src/.clang-format-ignore`.
`.github/workflows/premerge.yml` is what a pull request waits for: vcc built by clang and GCC with the
GCC job's tests, the generic (target-independent) tests, format-lint (every pre-commit hook on the changed
files), the arm64 tests without the longest, and the tree compiled by cl on Windows; a change under `vir/`,
`arch/` or `codegen/` adds the x86 tests and `passes` (each pass against VIR's interpreter).
`postmerge.yml` runs everything on what has landed on main: those in full, checks (VIR's verifier over the C and
C++ suites), wasm, asan, tsan, musl and the Windows targets; `macos.yml` does so on its own.  main may break
there: whoever landed the change fixes it forward, and looks at both after landing.  The Linux jobs
run in the prebuilt image of `.github/ci/Dockerfile` (Debian 13, clang 23, qemu).
`nightly.yml` runs every program at every level and code model on every target (`--preset nightly`, `nightly-wasm`), the projects of
`packages/`, and `vtest asm-random` with new seeds (by hand: `gh workflow run nightly.yml -f only=tests|random|packages -f seed=N`).
Read its run's summary in the morning: what is newly broken, still broken, or gave no result.
The test set is `cmake --workflow --preset JOB`: the vendored C suites under qemu and
the fast harnesses, no kernel, PostgreSQL or anything needing `work/`.
Locally, as CI: `(cd src && cmake --workflow --preset arm64)`; after landing the arm64 job runs the `generic` and `vcc` presets too
(on a Mac: `src/scripts/env/linux/vm.sh`, an arm64 Debian VM at native speed).  main is
protected: a pull request is required, and so is the check `required`, which asks for every job
of `premerge.yml` that the change needs: the website for documentation, the image and the targets
for source.  A new job there goes in its `needs`.  Admins are held to it, and the branch
need not be up to date.  Land with `gh pr merge N --merge` (`--auto` merges
when it is green); there is no `premerge` branch.  A new harness belongs in
`src/ci-tests.cmake` when it is fast and needs only the checkout.  The asan job also
builds the fuzz targets and replays `test/fuzz/regress` (`cmake --build --preset vcc --target fuzz-regress`).

Windows x64 is no longer paused (2026-12-17).  The MSVC host build
(`windows.yml`) and the x86_64-pc-windows-msvc target (`msvc.yml`) run in
`postmerge.yml` (a pull request only compiles the tree with cl), with `msvc.yml`'s self-hosting (`cross`, and `windows` and
`judge` after it: vcc's sources compiled by v++, linked and run), and
`windows-arm64.yml` for aarch64-pc-windows-msvc (`doc/PLAN-win-arm64.md`).  The MinGW-w64 target's jobs in `win64.yml` are still `if: false`
(manual only; VIR has no MinGW long double yet), its CI steps are gone from
src/ci-tests.cmake, and `libvccrt.a` is only built with `-DVCC_WIN64=ON`, so
the MinGW harnesses and commands in this file do not run in CI.  How those
jobs work is in `.github/workflows/win64.yml`.

## Issues
Open work is in GitHub issues, written so that someone who has read nothing else can act on
them.  The forms are in `.github/ISSUE_TEMPLATE/`; `gh issue create` does not apply them, so
follow #1825: the problem and why it matters, an example, **Today**, **Done when**, **Context**.
Labels: `bug` or `enhancement`, and one `area: ` label (`gh label list`).

Findings go to issues, not to a Markdown file: no `TODO.md`, `doc/REVIEW-*.md`, notes
or list of what is left.  A review's findings are one issue each.  A `doc/PLAN-*.md` is for the
design of larger work and links the issues of its steps.

Where the gap has a place in the code, mark it there, with the issue and why the code is as it is:
```cpp
// TODO: #12345 the count wraps from 65,280 sections; needs SHT_SYMTAB_SHNDX
```
- One comment, where the fix would go, instead of one at every place that is affected.
- No `TODO` without an issue, and none where the code shows nothing (a missing feature with no
  place yet).
- The fix removes the comment: `git grep '#12345'` before closing.

Before filing:
- Reproduce it on current main.  If you only read the code, write "By reading, not
  reproduced" under **Today**.
- Search open and closed issues (`gh issue list --state all --search "WORDS"`).  Add a new
  case to the issue that has the problem instead of opening a second one.
- A gap you can fix in the change you are making: fix it instead of filing it.

Writing, do this instead of that:
- One problem per issue, instead of a list of what a review found.
- A title with the symptom (`v++ x.cpp -o /dev/null fails`), instead of the function to change
  or an internal number (`R24-18`).
- The smallest program that shows it, instead of a paragraph that describes it.
- The exact message, value or number, with the commit and target, instead of "seems wrong" or
  "much slower".
- What you ran and saw, instead of a guess at the cause.  A cause you have confirmed is one
  sentence with a link to the line, at a commit.
- A result that can be checked and the test that shows it, instead of steps for the fix.
- Links to the commit, PR, file or `[label]/paragraph`, instead of retelling them.
- Two or three sentences before the example, instead of a summary, background and conclusion.
  No headings, tables, emoji, praise or account of how you worked.

Afterwards:
- Correct the issue's text when a fact changes, instead of adding a comment.  Comment only
  with what a reader needs and the text cannot hold; never "looking into this", progress or
  a repeat of the PR.
- Labels: `bug` or `enhancement`.  Leave priority to triage, and give the effect (wrong code,
  crash, valid code refused) in the text, which triage goes by.
- The PR that fixes it says `Fixes #N`.  Close one by hand only with the commit that fixed it
  or the reason.

## Review comments (CodeRabbit)
CodeRabbit no longer reviews by itself here (its free reviews need a repository with
10 stars; its comment on the PR says so and has a "Trigger review" box).  When a PR
does have a review, from it or from a person, read every comment before merging
and handle each one in a single pass.  Don't start an
argument in the thread.
- **Fix** (in this PR, with a test when it is code): a correctness bug, a
  missed error or cleanup path, a crash on bad input, a doc or plan status
  the change made untrue, a harness that would pass on failure.  Before you
  fix it, check the claim against the code (or against clang, for compiler
  behaviour): the reviewer may be wrong.
- **Decline** with a one-line reply giving the reason: anything that goes
  against this file or `doc/` (C++ library headers outside
  `vtest --check std-headers`'s allowlist, an off switch for what
  clang does, defensive checks of invariants the code already guarantees,
  diverging from clang's behaviour), style the formatter or `vtest --check lint`
  already decides, and speculative refactors.
- **Follow-up**: a valid point outside the PR's scope goes to an issue or
  the step's plan, and the reply names where.  Don't grow the PR for it.
- Resolve each thread after the fix is pushed or the reply is posted.
  Mention the fixes in the commit message ("CodeRabbit on #N").
- Comments on a docs-only or harness-only PR never block it: fix the real
  ones and merge.

## Working conventions
- Never commit anything under a `build/` directory, at any depth: `vtest` writes
  `build/vtest-failed/` below the directory it runs in (so `src/build/` too).
  `.gitignore` covers it; do not `git add -f` it, and check `git status`
  before `git add -A`.
- **No new environment variables.**  A new switch of vtest, vcc or a harness
  is a command-line option (vtest: `Options` in `src/bin/vtest/suite.h`, parsed
  in `suite.cpp`) or a CMake cache option; `getenv` in new code is rejected in
  review.  The existing `VTEST_*`/`VCC_*` variables stay until ported.
- **No test runs clang** (the compiler, clang-tidy, clang-query, clang-format): reference outputs are checked in; clang-tidy and clang-format run in the pre-commit hook only, never as a test or CI unit.  doc/PLAN-no-clang-in-tests.md.
- **No new harnesses in Python, shell or PowerShell** (`.py`, `.sh`, `.ps1`), and none that is
  there grows: what it lacks goes into `vtest`.  A test is a self-checking program
  (exit status) built and run by vtest, listed as a `vcc_test()` line in
  `src/tests.cmake`; the glue is CMake and C++, not a script.  (The Python that is
  left stays until it is ported: `src/scripts/README.md`.)
- **Running tests: one build, one run, never a process per test.**  A test that compiles
  a program and runs it on the host is a case of a `vtest` suite (`src/bin/vtest`, one
  `suite-NAME.cpp` each), judged against its checked-in expectation; no other compiler
  runs (`doc/TESTING.md`).
- All documentation, comments and messages are in English (prompts may be
  in Swedish).
- **Every miscompile fix adds an entry to `doc/CODEGEN-miscompiles.md`**, in the same
  pull request, with a test that was seen to fail without the fix.  The file has the
  template and what counts; its table collects the structures the entries ask for.
  Read it before redesigning a part of the code generator.
- Commit after each completed step (small, self-contained commits with a
  message saying what changed and how it was verified).
- Every pull request's base is main.  A PR stacked on another PR's branch
  still targets main (its diff shows the lower PR's commits until that one
  merges; say "on top of #N" in the description).  Do not open, retarget or
  merge a PR into another branch unless the user asks for that PR.
- C++ library: only the header-only, non-allocating headers that
  `vtest --check std-headers` allows (`<utility>`, `<bit>`, `<type_traits>`,
  `<concepts>`, `<limits>`, `<initializer_list>`, `<cstdint>`, `<cstddef>`,
  `<array>`, `<algorithm>`, `<atomic>`, `<optional>`, `<source_location>`, `<ranges>`,
  `<string_view>`), and only in C++-only code (code that
  is still C stays C).  Containers, strings, streams,
  `std::function`, smart pointers and `std::stable_sort` allocate and stay
  banned; `std::sort` gets a comparator (libc++ keeps the plain one in its
  dylib); `std::atomic` only of lock-free sizes.  Reasons and measurements:
  `doc/RESEARCH-std-freestanding.md`; CI runs the check.
- **Two bump allocators**: `common/block-arena.h` (`BlockArena`, takes blocks as it fills) and
  `common/region.h` (`Region`, over reserved address space).  Write no other:
  `vtest --check arenas` (CI, and the pre-commit hook).
- **One growable array: `common/vector.h`** (`vector`, with `std::vector`'s names; the C++
  front end's is `common/owned-array.h`'s `OwnedArray`).  Call no `realloc` and double no capacity of your own.
  `vtest --check arrays` (CI, and the pre-commit hook) refuses it; an exception is a row
  there with its reason.
- **One byte and text buffer: `common/buffer.h`** (`Buffer`; `text-buffer.h` has the code
  generator's appends to it, `OwnedBuffer` frees one), written by `port::file_write_all`.
  `vtest --check buffers` (CI, and the pre-commit hook).
- **One hash table: `common/hash-table.h`** (`unordered_map`, `unordered_set`, `HashIndex`,
  `FixedHashIndex`, and `atomic_table_get` for what threads share).  Write no probe
  loop, bucket array or growth of your own, and no class around it that only
  forwards; what it cannot do is added to it.  `vtest --check hash-tables` (CI, and
  the pre-commit hook) refuses others; an exception is a row there with its reason.
- **One set of hash functions, `common/hash.h`, and of byte helpers, `common/bytes.h`**
  (load, store, `valign_up`) and `common/leb128.h`: `vtest --check hashes` and
  `vtest --check bytes` (CI, and the pre-commit hook).
- Modern C++: `.clang-tidy` enables clang-tidy's
  modernize checks by name (`auto`, range-`for`, designated initializers,
  named casts, `= default`, `override`, structured bindings, ...);
  `vtest --check lint` (CI, and the pre-commit hook) holds them against
  `src/scripts/cxx-lint-baseline.json`, so new code meets them.  Readable, modern
  code wins over the older style where they disagree.  The checks left out,
  each with its reason, are listed in `.clang-tidy`.
- Clang is the reference: when behaviour is unclear, test it against clang
  on a small file before implementing.
- Measure before and after performance work; report numbers in the plan.
