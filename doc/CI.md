# CI and merging

How to write a test is in [TESTING.md](TESTING.md); this says what runs where, and how a change lands.

## What runs

| Workflow | When | What |
| --- | --- | --- |
| `premerge.yml` | a pull request | vcc built by clang and by GCC with the GCC job's tests, the `generic` (target-independent) tests, `format-lint` (every pre-commit hook on the changed files), the arm64 tests without the longest, and the tree compiled by `cl`; a change under `vir/`, `arch/` or `codegen/` adds the x86 tests and `passes` (each pass against VIR's interpreter).  A change to documentation alone builds only the website |
| `postmerge.yml`, `macos.yml` | what has landed on main | the same in full, `checks` (VIR's verifier over the C and C++ suites), wasm, asan, tsan, musl and the Windows targets; macOS on its own |
| `nightly.yml` | every night | every program at every level and code model on every target (`--preset nightly`, `nightly-wasm`), the projects of `packages/`, and `vtest asm-random` with new seeds.  By hand: `gh workflow run nightly.yml -f only=tests\|random\|packages -f seed=N` |

- The Linux jobs run in the prebuilt image of `.github/ci/Dockerfile` (Debian 13, clang 23, qemu).
- The test set is `cmake --workflow --preset JOB`: the vendored C suites under qemu and the fast harnesses; no kernel, PostgreSQL or anything that needs `work/`.
- Locally, as CI: `(cd src && cmake --workflow --preset arm64)`.  After landing, the arm64 job runs the `generic` and `vcc` presets too.  On a Mac, `src/scripts/env/linux/vm.sh` is an arm64 Debian VM at native speed.
- The asan job also builds the fuzz targets and replays `test/fuzz/regress` (`cmake --build --preset vcc --target fuzz-regress`).
- A new harness belongs in `src/ci-tests.cmake` when it is fast and needs only the checkout.

## Windows

`windows.yml` (the MSVC host build), `msvc.yml` (x86_64-pc-windows-msvc, and self-hosting: `cross`, then `windows` and `judge`, vcc's sources compiled by v++, linked and run) and `windows-arm64.yml` ([PLAN-win-arm64.md](PLAN-win-arm64.md)) run after landing; a pull request only compiles the tree with `cl`.

The MinGW-w64 jobs in `win64.yml` are `if: false`, manual only: VIR has no MinGW `long double` yet.  `libvccrt.a` is only built with `-DVCC_WIN64=ON`.

## The pre-commit hook

`pre-commit install`, after installing the Python package `pre-commit`.  It formats the staged sources with the pinned clang-format and runs the source checks; CI runs the same hooks on the changed files.  When it changes a file, the commit did not happen: review, stage and commit again.  Exclusions are in `src/.clang-format-ignore`.

## Landing

- main is protected, for admins too: a pull request, and the check `required`, which asks for every job of `premerge.yml` that the change needs.  A new job there goes in its `needs`.  The branch need not be up to date.
- `gh pr merge N --merge`; `--auto` merges when it is green.
- main may break in `postmerge.yml`: whoever landed the change looks at it and at `macos.yml` afterwards, and fixes forward.
- Read the nightly run's summary in the morning: what is newly broken, still broken, or gave no result.
