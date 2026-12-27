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

**SQLite.** Both builds produced the same verification hash in SQLite’s `speedtest1`. Under Wine, the vcc binary took 1.15× as long to run that test as the Clang binary (2026-11-14).

**Linux.** On a Ryzen 7 9700X, six vcc workers compiled the same object jobs Clang built from an arm64 configuration derived from `allmodconfig`. The vcc batch took 84 s of wall time. This run ended at object emission.

Both were measured on 2026-11-15. Code generation has changed a lot since, and neither run is recorded again.

For an end-to-end build, the smaller arm64 configuration took **9.9 s** on an M1 Pro and booted Debian.

## 🔧 Build and try it

[doc/BUILDING.md](doc/BUILDING.md) describes the CMake presets, options and tests.

Build with clang on Apple Silicon or Linux (arm64 or x86-64). To compile and run a C program on x86-64 Linux:

```sh
(cd src && cmake --preset vcc && cmake --build --preset vcc)
export PATH="$PWD/build/linux/src:$PATH"   # build/src on macOS
echo 'int main(void) { return 0; }' > foo.c
v++ -o main foo.c
./main
```

`v++` links by itself, with `vlink`, on x86-64 Linux (against the host's glibc development files), on arm64 macOS (against the installed SDK) and for MinGW-w64. For the other targets it makes objects (`-c`); link those with the platform's linker. Run `v++ --help` for compiler options.

### macOS on Apple Silicon

`v++ hello.cpp -o hello` compiles against the SDK's headers and libc++ and links with `vlink`, without clang or Apple's `ld` (the Command Line Tools or Xcode supply the SDK). Libraries (`-l`, `-L`), frameworks (`-framework`), static archives and `-rpath` work, and CMake accepts `v++` as its compiler.

| | arm64 macOS |
| --- | --- |
| C and C++ programs, exceptions, threads, `thread_local` | supported; the suites CI runs pass natively |
| Self-hosting | vcc builds itself with `v++` and `vlink`, and the result builds the same objects again |
| Debug information (`-g`) | accepted, not written yet |
| Dylibs, bundles and `-r` in `vlink` | not yet; link those with Apple's `ld` |
| x86-64 macOS | not supported |

What is left is in [TODO.md](TODO.md), "macOS, what is left".

### Building on Windows

vcc builds with MSVC (`cl`) on Windows x64 with the same commands as on Linux and macOS, from any prompt
(`src/msvc-environment.cmake` loads cl's environment itself; no developer prompt is needed):

```powershell
cd src
cmake --preset vcc
cmake --build --preset vcc
```

Then `vtest --tests` from the build directory runs the tests ([TESTING](doc/TESTING.md)).

What has to be installed, each on `PATH` (CI's `windows-2025` runner has all four):

| Tool | Version | Why |
| --- | --- | --- |
| Visual Studio or Build Tools with the C++ x64 tools (`Microsoft.VisualStudio.Component.VC.Tools.x86.x64`) | VS 2022 or later; 14.52 (VS 18) is what we test | `cl`, `link`, the Windows SDK; found through `vswhere` |
| CMake | 3.25 or later | the build (presets, workflow presets) |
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

What is implemented, module by module, with test numbers and known gaps: **[doc/STATUS.md](doc/STATUS.md)**.

- **C++.** The main focus. C++20 is the default edition and the one the analysis is written for; C++11 to C++17 work less well. What the front end does not handle yet is a compile error that says why.
- **C.** Maintained. The preprocessor is compared with clang token for token on the kernel's translation units.
- **Code generation.** Every optimization level goes through VIR, vcc's SSA intermediate representation, with its own register allocator and loop vectorizer ([specification](doc/SPEC-vir.md), [levels and passes](doc/OPTIMIZATION.md)).
- **Programs that build.** Real projects are vcpkg ports in [packages/](packages/), built by `v++` and running their own tests: SQLite, FFmpeg, Stockfish, OpenTTD, V8, PostgreSQL, Skia, WebKit and libraries they need.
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

All of them, or one group:

```sh
build/linux/src/vtest --tests -L fast -j 6       # the fast ones
build/linux/src/vtest --tests --preset x86       # what one CI job runs
```

A new test is a `vcc_test(...)` line in [src/tests.cmake](src/tests.cmake); programs a test compiles and runs go through vtest (one build process, one run process, see [contributor notes](AGENTS.md)).

Run the arm64 CI suite locally with `(cd src && cmake --workflow --preset arm64)`. For sanitizer builds, use `cmake --build --preset vcc-asan` or `vcc-tsan`. The [contributor notes](AGENTS.md) cover file-by-file builds, fuzzing and the kernel parity tests.

## Continuous integration

Every pull request runs [`premerge`](.github/workflows/premerge.yml), one reusable workflow per target.  Every job but the macOS ones is a required check on `main`.

| Workflow | Runner | What it checks |
| --- | --- | --- |
| [x86](.github/workflows/x86.yml) | ubuntu-24.04 | generic and x86-64 suites, VIR verifier, pass equivalence, ASan, TSan, format and lint |
| [arm64](.github/workflows/arm64.yml) | ubuntu-24.04-arm | the arm64 Linux suites, natively |
| [macos](.github/workflows/macos.yml) | macOS | the arm64 macOS suites, natively, and vcc built by itself |
| [musl](.github/workflows/musl.yml) | ubuntu-24.04 | a musl host |
| [windows](.github/workflows/windows.yml) | windows-2025 | vcc built with MSVC, its tests |
| [msvc](.github/workflows/msvc.yml) | windows-2025 + Linux | the `x86_64-pc-windows-msvc` target; off today |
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
| `src/bin/<prog>/` | each program's `main`: `v++`, `vasm`, `vbuild`, `vtest`, `virtest`, `viralloc`, `lextest` |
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
| [packages/](packages/) | real projects as vcpkg ports, built by `v++` |
| [doc/](doc/) | status, plans, specifications and research ([index](doc/README.md)) |

Most directories under `src/` have their own README.

[src/README.md](src/README.md) has the file map.

## Documentation

All documentation (plans, status notes, specs, research notes and agent
notes) is in English.

- [STATUS.md](doc/STATUS.md): what is implemented, and what is not
- [PLAN-release.md](doc/PLAN-release.md): what vcc 1.0 is and its release gates
- [PLAN-sema2-migration.md](doc/PLAN-sema2-migration.md): the rewrite of the C++ analysis
- [SPEC-vir.md](doc/SPEC-vir.md), [OPTIMIZATION.md](doc/OPTIMIZATION.md): the SSA IR and the optimizer
- [doc/README.md](doc/README.md): every document
- [TODO.md](TODO.md): what is left before a production compiler, each item with its validation

## License

vroom and vcc are released under the [MIT License](LICENSE).

The vendored test suites under `src/test/` keep their own licenses
(for example GPL-3.0 for gcc c-torture and LGPL-2.1 for tcc tests2).
[src/test/README.md](src/test/README.md) lists each suite with
its source and license.
