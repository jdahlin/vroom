<h1 align="center">
  <a href="doc/logos/hairpin-cartoon.png"><img src="doc/logos/hairpin-cartoon.png" alt="vroom" width="420"></a>
</h1>

<p align="center"><b>A fast C and C++ toolchain: compiler, assembler and linker.</b></p>

<p align="center">
  <a href="https://github.com/jdahlin/vroom/actions/workflows/premerge.yml?query=branch%3Amain"><img alt="premerge" src="https://github.com/jdahlin/vroom/actions/workflows/premerge.yml/badge.svg?branch=main"></a>
  <a href="https://github.com/jdahlin/vroom/actions/workflows/nightly.yml"><img alt="nightly" src="https://github.com/jdahlin/vroom/actions/workflows/nightly.yml/badge.svg"></a>
  <a href="https://github.com/jdahlin/vroom/releases"><img alt="release" src="https://img.shields.io/github/v/release/jdahlin/vroom?include_prereleases&sort=semver"></a>
  <a href="LICENSE"><img alt="MIT license" src="https://img.shields.io/github/license/jdahlin/vroom"></a>
  <img alt="C++23" src="https://img.shields.io/badge/built%20with-C%2B%2B23-blue">
  <img alt="platforms" src="https://img.shields.io/badge/targets-Linux%20%7C%20macOS%20%7C%20Windows-lightgrey">
</p>

<p align="center">
  <a href="#-build-and-try-it">Build</a> ·
  <a href="#compiler-status">Status</a> ·
  <a href="#continuous-integration">CI</a> ·
  <a href="doc/TESTING.md">Testing</a> ·
  <a href="doc/README.md">Docs</a> ·
  <a href="doc/PLAN-release.md">Road to 1.0</a>
</p>

The compiler driver is `v++`: one compile job per process, clang's command line. GNU make drives make-based builds; `vbuild` is meant to replace ninja for Ninja-generated ones and does not support `dyndep` yet.

## ⏱️ Compile times

| Workload | Clang `-O2` | vcc `-O2` | Compile speedup |
| --- | ---: | ---: | ---: |
| SQLite 3.50.4, compile `sqlite3.c` for x86-64 Windows | 12.9 s | 0.60 s | **22×** |
| Linux 7.4-rc2, compile 36,269 arm64 kernel and module objects (compiler CPU time) | 14,304 s | 503 s | **28×** |

**SQLite.** Both builds produced the same verification hash in SQLite’s `speedtest1`. Under Wine, the vcc binary took 1.15× as long to run that test as the Clang binary. [SQLite benchmark notes](doc/PLAN-win64.md#win8-2026-11-14-zlib-sqlite-and-ffmpegs-c-fallbacks-by-vccs-own-toolchain-under-wine)

**Linux.** On a Ryzen 7 9700X, six vcc workers compiled the same object jobs Clang built from an arm64 configuration derived from `allmodconfig`. The vcc batch took 84 s of wall time. This run ended at object emission.

For an end-to-end build, the smaller arm64 configuration took **9.9 s** on an M1 Pro and booted Debian.

## 🔧 Build and try it

[doc/BUILDING.md](doc/BUILDING.md) describes the CMake presets, options and tests.

Build with clang on Apple Silicon or Linux (arm64 or x86-64). To compile and run a native C program:

```sh
(cd src && cmake --preset vcc && cmake --build --preset vcc)
case "$(uname -s)" in
  Linux) export PATH="$PWD/build/linux/src:$PATH" ;;
  Darwin) export PATH="$PWD/build/src:$PATH" ;;
esac
echo 'int main(void) { return 0; }' > foo.c
v++ -o main foo.c
./main
```

Native Linux linking uses the host glibc development files and, on arm64 Linux, the system linker. Run `v++ --help` for compiler options.

### Building on Windows

vcc builds with MSVC (`cl`) on Windows x64 with the same commands as on Linux and macOS, from any prompt
(`src/msvc-environment.cmake` loads cl's environment itself; no developer prompt is needed):

```powershell
cd src
cmake --preset vcc
cmake --build --preset vcc
ctest --preset vcc
```

What has to be installed, each on `PATH` (CI's `windows-2025` runner has all four):

| Tool | Version | Why |
| --- | --- | --- |
| Visual Studio or Build Tools with the C++ x64 tools (`Microsoft.VisualStudio.Component.VC.Tools.x86.x64`) | VS 2022 or later; 14.52 (VS 18) is what we test | `cl`, `link`, the Windows SDK; found through `vswhere` |
| CMake | 3.25 or later | the build and `ctest` (presets, workflow presets) |
| Ninja | any recent | the generator the presets name |
| Python 3 | 3.9 or later | generates the builtin tables (`tools/gen-builtin-registrations.py`) |

No LLVM, clang or Linux build is needed.  `cmake --workflow --preset windows` is what the premerge job runs
(`.github/workflows/windows.yml`); the status of the Windows host port is `doc/PLAN-msvc-host.md`.

For the kernel benchmark, set up the kernel tree under `work/linux` using the [build environment](src/scripts/env/), then build and boot the image:

```sh
python3 src/scripts/boot-test.py --kernel work/build-X/arch/arm64/boot/Image --timeout 60
```


## Compiler status

The targets are arm64 and x86-64 Linux (ELF), macOS arm64 (Mach-O) and Windows x64: `x86_64-pc-windows-msvc` ([doc/PLAN-msvc.md](doc/PLAN-msvc.md)), and MinGW-w64, whose CI jobs run by hand only ([doc/PLAN-win64.md](doc/PLAN-win64.md)).

- **C++.** The C++ front end is the main focus and is roughly 90% done; what it does not handle yet is a compile error with the reason, never a silent miscompile.
- **C.** The C front end is in maintenance. The preprocessor matches clang token for token on kernel translation units; macro dumps, dependency lists, include traces and line markers have byte-for-byte checks.
- **Code generation.** Every optimization level goes through VIR, vcc's SSA intermediate representation, with its own register allocator and loop vectorizer. This part is in the middle of large refactorings. [VIR specification](doc/SPEC-vir.md)
- **Programs that build.** PostgreSQL, SQLite, zlib and FFmpeg build with vcc.
- **Diagnostics.** vcc supports clang-compatible locations and flags, JSON, SARIF and HTML output, plus `--fix` and `--explain ID`.

## Tests

How to run, select and write tests: **[doc/TESTING.md](doc/TESTING.md)**.

```sh
build/linux/src/vtest vcc -j 6     # our own regression programs (expected output checked in)
build/linux/src/vtest abi          # callers and callees by vcc, against clang's checked-in results
build/linux/src/vtest diag -j 6    # diagnostic text, locations and flags
build/linux/src/vtest vir -j 6     # the IR parser, printer and verifier
build/linux/src/vtest --check all --check  # source checks
```

Tests are CMake's: configure and build as above, then run them with CTest from `src/`:

```sh
cd src
cmake --preset vcc && cmake --build --preset vcc
ctest --preset vcc                 # every test in src/tests.cmake
ctest --preset x86                 # one label (x86, vtest, vir); or ctest --test-dir ../build/cmake/vcc -L vtest -R NAME
```

A new test is a `vcc_test(...)` line in [src/tests.cmake](src/tests.cmake); programs a test compiles and runs go through vtest (one build process, one run process, see [contributor notes](AGENTS.md)).

Run the arm64 CI suite locally with `(cd src && cmake --workflow --preset arm64)`. For sanitizer builds, use `cmake --build --preset vcc-asan` or `vcc-tsan`. The [contributor notes](AGENTS.md) cover file-by-file builds, fuzzing and the kernel parity tests.

## Continuous integration

Every pull request runs [`premerge`](.github/workflows/premerge.yml), one reusable workflow per target; all its jobs are required checks on `main`.

| Workflow | Runner | What it checks |
| --- | --- | --- |
| [x86](.github/workflows/x86.yml) | ubuntu-24.04 | generic and x86-64 suites, VIR verifier, pass equivalence, ASan, TSan, format and lint |
| [arm64](.github/workflows/arm64.yml) | ubuntu-24.04-arm | the arm64 Linux suites, natively |
| [macos](.github/workflows/macos.yml) | macOS | Mach-O, arm64 macOS |
| [musl](.github/workflows/musl.yml) | ubuntu-24.04 | a musl host |
| [windows](.github/workflows/windows.yml) | windows-2025 | vcc built with MSVC, `ctest` |
| [msvc](.github/workflows/msvc.yml) | windows-2025 + Linux | the `x86_64-pc-windows-msvc` target |
| [nightly](.github/workflows/nightly.yml) | ubuntu-24.04 | `vtest asm-random` with new seeds |

Jobs run in the image built by [ci-image](.github/workflows/ci-image.yml) from [.github/ci/Dockerfile](.github/ci/Dockerfile). Latest runs: [actions](https://github.com/jdahlin/vroom/actions).

## Repository layout

| Path | What |
|---|---|
| [src/](src/) | the toolchain, laid out after PostgreSQL's tree |
| `src/frontend/` | the language side: `lex/`, `pp/`, `cplusplus/` (C++), `c/` (C) |
| `src/codegen/`, `src/vir/` | code generation from the AST, and VIR, the SSA IR every level goes through |
| `src/as/`, `src/obj/`, `src/ld/` | assembler, in-memory object, linker |
| `src/diag/` | the diagnostics engine |
| `src/driver/` | compile jobs |
| `src/bin/<prog>/` | each program's `main`: `vcc` (shim), `v++`, `vasm`, `lextest`, `virtest`, `viralloc` |
| `src/include/` | the headers modules share, at their module's path (`common/region.h`, `frontend/pp/pp.h`) |
| `src/common/`, `src/port/` | shared data structures; host-specific code |
| `src/headers/` | vcc's own `<arm_neon.h>`, `<stdatomic.h>`, ... |
| `src/tools/` | generators of checked-in source (`gen-*`) |
| `src/arch/<cpu>/` | per-CPU code: `a64`, `x64` |
| `src/platform/<os>/` | per-OS object formats: `linux` (ELF), `darwin` (Mach-O), `win` (COFF/PE) |
| [src/test/](src/test/) | test suites (own, plus vendored gcc c-torture, tcc tests2 and others) |
| [src/test/fuzz/](src/test/fuzz/) | libFuzzer targets for the lexer, preprocessor and diagnostics |
| `src/third_party/` | vendored data the build reads (clang's builtin tables) |
| [src/scripts/](src/scripts/) | harnesses: parity against clang, test runners, benchmarks, kernel build and boot |
| [.github/ci/](.github/ci/), [src/scripts/env/](src/scripts/env/) | CI scripts, kernel configs and the Linux/macOS environments |
| [doc/](doc/) | plans, specs, research notes and reviews ([index](doc/README.md)) |

Most directories under `src/` have their own README.

[AGENTS.md](AGENTS.md) has the full per-file map.

## Documentation

All documentation (plans, status notes, specs, research notes and agent
notes) is in English.

- [PLAN-cxx-sema.md](doc/PLAN-cxx-sema.md): the C++ front end
- [PLAN-release.md](doc/PLAN-release.md): what vcc 1.0 is and its release gates
- [PLAN-vir.md](doc/PLAN-vir.md), [SPEC-vir.md](doc/SPEC-vir.md): the SSA IR
- [PLAN-x86.md](doc/PLAN-x86.md), [PLAN-diag.md](doc/PLAN-diag.md): further targets and diagnostics
- `doc/RESEARCH-*.md`: preprocessor, VIR, register allocation, vectors, diagnostics
- [TEST.plan](doc/TEST.plan): external C test suites and how vcc is validated against them
- [TODO.md](TODO.md): what is left before a production compiler, each item with its validation

## License

vroom and vcc are released under the [MIT License](LICENSE).

The vendored test suites under `src/test/` keep their own licenses
(for example GPL-3.0 for gcc c-torture and LGPL-2.1 for tcc tests2).
[src/test/README.md](src/test/README.md) lists each suite with
its source and license.
