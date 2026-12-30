# Building and testing with CMake

vcc is built with CMake and Ninja. The presets are in `src/CMakePresets.json`, so run these commands from `src/`. You need CMake 3.28 or later (for C++ modules), Ninja, Python 3 and clang (or MSVC on Windows, below).

## Build

```bash
cmake --preset vcc
```

```bash
cmake --build --preset vcc
```

The first command configures (once); the second builds, and reconfigures by itself when a `CMakeLists.txt` changes. The build tree is `build/cmake/vcc/` and the tools go to `build/linux/src/` (`build/src/` on macOS), both under the repository root.

Useful variations:

| Command | What |
|---|---|
| `cmake --build --preset vcc -j 8` | limit the parallel jobs |
| `cmake --build --preset vcc --target vtest` | one target |
| `cmake --build --preset vcc --target help` | list the targets |
| `cmake --build --preset vcc -v` | print the commands |
| `cmake --preset vcc --fresh` | configure from scratch, dropping the cache |
| `cmake --list-presets=all` | list every preset |

## Other variants

Each has its own build tree, and its tools go to their own directory.

| Preset | What |
|---|---|
| `release` | the tools with ThinLTO, in `build/release/src/`: for a release and for benchmarks (below) |
| `vcc-asan` | AddressSanitizer and UBSan |
| `vcc-tsan` | ThreadSanitizer |
| `vcc-gcc` | built with GCC, 15 or later |

### Release build

```bash
cmake --preset release && cmake --build --preset release
```

ThinLTO inlines across source files, which the C++ front end gains from most: it has many small functions called from other files. Medians of 11 alternating runs on one x86-64 CPU (2026-12-23, `-fsema2`):

| Input | Cycles, `vcc` | Cycles, `release` | |
|---|---|---|---|
| eight libstdc++ headers, `-fsyntax-only` | 900M | 700M | -22% |
| Stockfish `search.cpp`, `-fsyntax-only` | 2854M | 2134M | -25% |
| Stockfish `search.cpp`, `-O2 -c` | 3506M | 2766M | -21% |
| SQLite (C), `-O2 -c` | 4323M | 4185M | -3% |

The objects are the same. `vcc` stays the preset to develop with: v++ from scratch took 47 s against 72 s, and after a change to a file whose functions many others call 1.5 s against 8.4 s. Compare speed with another compiler on the `release` build. On Windows, cl has no ThinLTO and the preset does not configure.

## Options

Set at configure time with `-D`, for example `cmake --preset vcc -DVCC_LTO=-flto=thin`. The value stays in the cache until changed or until `--fresh`.

| Option | Default | What |
|---|---|---|
| `VCC_WERROR` | `ON` | warnings are errors |
| `VCC_EXTRA_WARNINGS` | `ON` | warnings beyond `-Wall -Wextra` |
| `VCC_CCACHE` | `ON` | compile through ccache when installed |
| `VCC_SANITIZE` | empty | `address` or `thread` (what the sanitizer presets set) |
| `VCC_LTO` | empty | LTO flag |
| `VCC_PGO` | empty | PGO flag |
| `VCC_HOST_CPU` | per host | host CPU flags |
| `VCC_OUT` | `build/linux/src` | where the tools go |
| `VCC_LEX_SCALAR` | `OFF` | the scalar lexer |
| `VCC_WIN64` | `OFF` | the Windows x64 (MinGW) run-time library |

## Test

Tests are registered in `src/tests.cmake` and `src/ci-tests.cmake`. Build first.

vtest runs them: configuring writes the list (`build/linux/src/vtest-tests.list`, src/cmake/test-list.cmake), and
`vtest --tests` selects and runs it from the repository root (`cmake --build --preset tests-vcc` does the same from `src/`).

```bash
build/linux/src/vtest --tests
```

| Command | What |
|---|---|
| `vtest --tests --preset x86` | one label (also `vtest`, `vir`, `checks`, `passes`, ...) |
| `vtest --tests -R NAME` | tests whose name matches (`-E` excludes; `-L`/`-LE` by label) |
| `vtest --tests -N` | list, run nothing |
| `vtest --tests -V` | every test's output (a failure's is always shown; logs in `build/linux/src/vtest-tests-out/`) |
| `vtest --tests -j 8` | run in parallel |

Many tests are suites of `vtest`, which can be run directly from the repository root:

```bash
build/linux/src/vtest vcc -j 6
```

`vtest NAME -k TEXT` picks cases, and `vtest --check all --check` runs the source checks.

The package builds (real projects through vcpkg, label `packages`, registered when a vcpkg checkout is found) are slow, so the vcc preset leaves them out. To run them:

```bash
build/linux/src/vtest --tests --preset packages
```

## Workflows: a whole CI job

A workflow preset configures, builds and tests (its last step builds `tests-NAME`, which runs `vtest --tests --preset NAME`) in one command. The names match the CI jobs: `arm64`, `generic`, `x86`, `checks`, `passes`, `asan`, `tsan`, `musl`, `macos`, `msvc`, `windows`, `gcc`, and for the nightly `nightly` and `nightly-wasm`.

```bash
cmake --workflow --preset x86
```

## Windows (MSVC)

The same commands work with `cl` from any prompt (`src/msvc-environment.cmake` loads its environment). Install Visual Studio or Build Tools 2022 or later with the C++ x64 tools, CMake, Ninja and Python 3, then:

```powershell
cmake --workflow --preset windows
```

See [PLAN-msvc-host.md](https://github.com/jdahlin/vroom/blob/main/doc/PLAN-msvc-host.md) for the status of the Windows host port.
