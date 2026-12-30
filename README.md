<h1 align="center">
  <a href="doc/logos/hairpin-cartoon.png"><img src="doc/logos/hairpin-cartoon.png" alt="vroom" width="420"></a>
</h1>

<p align="center"><b>A fast C and C++ toolchain: compiler, assembler and linker.</b></p>

<p align="center">
  <a href="https://github.com/jdahlin/vroom/actions/workflows/postmerge.yml?query=branch%3Amain"><img alt="postmerge" src="https://github.com/jdahlin/vroom/actions/workflows/postmerge.yml/badge.svg?branch=main"></a>
  <a href="https://github.com/jdahlin/vroom/actions/workflows/nightly.yml"><img alt="nightly" src="https://github.com/jdahlin/vroom/actions/workflows/nightly.yml/badge.svg"></a>
  <a href="LICENSE"><img alt="MIT license" src="https://img.shields.io/github/license/jdahlin/vroom"></a>
  <img alt="C++23" src="https://img.shields.io/badge/built%20with-C%2B%2B23-blue">
  <img alt="platforms" src="https://img.shields.io/badge/targets-Linux%20%7C%20macOS%20%7C%20Windows%20%7C%20WebAssembly-lightgrey">
</p>

<p align="center">
  <a href="#status">Status</a> ·
  <a href="#compared-with-clang">Compared with clang</a> ·
  <a href="#optimization">Optimization</a> ·
  <a href="#build-and-try-it">Build</a> ·
  <a href="#continuous-integration">CI</a> ·
  <a href="doc/TESTING.md">Testing</a> ·
  <a href="doc/README.md">Docs</a> ·
  <a href="doc/PLAN-release.md">Road to 1.0</a>
</p>

<!-- --8<-- [start:intro] -->

vroom has its own compiler, assembler and linker. It does not use LLVM's libraries, and needs no clang when it runs. The compiler driver is `v++`. It takes clang's command line, and clang is the reference for how it should behave.

It is **not released yet**. On x86-64 Linux it builds large real programs, Chromium's `headless_shell`, V8, WebKit and PostgreSQL among them. Other platforms are further behind; the platform table says how far.

<!-- --8<-- [end:intro] -->

## Status

As of 2026-12-27. Checked by compiling for each target with `main`, and against that day's [CI run](https://github.com/jdahlin/vroom/actions/runs/52112273960), where every job passed. Linux arm64 is from the [CI run](https://github.com/jdahlin/vroom/actions/runs/52175697247) of [#1760](https://github.com/jdahlin/vroom/pull/1760).

### Platforms

<!-- --8<-- [start:platforms] -->

| Target | C | C++ | Exceptions in C++ | `v++` links | Tested in CI |
| --- | :---: | :---: | :---: | :---: | --- |
| **Linux x86-64** | ✅ | ✅ | ✅ | ✅ | all suites, plus ASan and TSan |
| **Linux arm64** | ✅ | ✅ | ✅ | ✅ | all suites, run natively; ASan, TSan and the optimizer's equivalence tests run on x86-64 only |
| **macOS arm64** | ✅ | ✅ | ✅ | ✅ | C and C++ programs, run natively, and `v++` building itself |
| **Windows x86-64**, MSVC ABI | ✅ | ✅ | ✅ | ❌ | v++ compiles its own sources; the result builds 157 C++ programs, and all pass |
| **Windows arm64**, MSVC ABI | ✅ | ✅ | ✅ | ❌ | C++ programs compiled on Linux, linked by `link.exe` and run on Windows on arm64 |
| **Windows x86-64**, MinGW | ✅ | ❌ | ❌ | ✅ | no |
| **WebAssembly**, wasm32 and wasm64 | ✅ | ✅ | ✅ | ❌ | C and C++ programs, run under Node.js |

Where `v++` does not link, compile with `-c` and use the platform's linker.

- **MSVC ABI:** the Windows SDK's `<windows.h>` compiles. Microsoft's own `<vector>`, `<string>`, `<memory>` and `<type_traits>` do not yet; CI uses libc++'s headers.
- **Windows arm64:** new. Compiled code runs under Wine as well, and calls clang's and is called by it. `vlink` links the programs; see [PLAN-win-arm64.md](https://github.com/jdahlin/vroom/blob/main/doc/PLAN-win-arm64.md) for the ABI and what is left.
- **Linux arm64:** `v++` links programs, but not shared libraries (`-shared`) yet.
- **macOS:** `v++` links against the installed SDK with vroom's own linker: libraries, frameworks, static archives and `-rpath`. It makes programs, dynamic libraries (`-dynamiclib`) and bundles (`-bundle`), with `-g` for lldb and `dsymutil`. It builds itself, and the result builds identical objects. Not yet: `-r`, and `-dead_strip` removes nothing.
- **WebAssembly:** for Emscripten, with `v++` in clang's place and `vlink`, which links WebAssembly, in `wasm-ld`'s. That way Emscripten's C and C++ libraries build, and small programs with iostreams, exceptions and threads run on both targets.
    - `v++` links a module itself where a C library, or none (`-nostdlib`), is given; for Emscripten's, run emcc.
    - Exceptions need `-fwasm-exceptions`; those through JavaScript are refused.
    - The 128-bit SIMD instructions (`-msimd128`) work as builtins, through `<wasm_simd128.h>` and as the operators of vector types, and loops are vectorized with them.
    - SQLite, zlib, liblzma, lzo and libpng build through vcpkg, and SQLite's `fuzzcheck` passes on both targets.
- **Not supported:** macOS on Intel and RISC-V.

vroom itself builds on Linux (glibc and musl), macOS arm64 and Windows x86-64, with clang, GCC, Apple's clang or MSVC.

<!-- --8<-- [end:platforms] -->

<!-- --8<-- [start:standards] -->

### C++ standards

Written for C++20, the default. ✅ compiles and runs, ❌ is refused with an error.

| Standard | Works | Does not work yet |
| --- | --- | --- |
| **C++11** | ✅ lambdas, `auto`, move semantics, variadic templates, `constexpr`, `thread_local`, exceptions, user-defined literals | |
| **C++14** | ✅ generic lambdas, return type deduction, variable templates, loops in `constexpr` | ❌ defining a function with `throw(int)` (C++14 and older) |
| **C++17** | ✅ structured bindings, `if constexpr`, fold expressions, class template argument deduction, guaranteed elision, inline variables | |
| **C++20** | ✅ concepts, `<=>`, coroutines, `consteval`, `constinit`, class-type template parameters, `std::vector` in `constexpr`, `<ranges>`, `<format>` | ❌ modules and header units |
| **C++23** | ✅ explicit object parameters, `if consteval`, multidimensional `[]`, static `operator()`, `auto(x)`, `[[assume]]`, `<expected>`, `<print>`, `<generator>` | ❌ `import std` |
| **C++26** | ✅ pack indexing, structured binding packs, `= delete("reason")`, `constexpr` placement new, `#embed` | ❌ `_` as a placeholder, structured bindings as conditions, expansion statements, contracts, reflection |

- **How this was checked:** one or more small programs per row, run at `-O0` and `-O2` next to clang 23. They show that a feature works, not that every corner of it does. Contracts and reflection fail in clang 23 too.
- **Against clang's own tests:** all 1,017 of its C++20 conformance test runs that we use (`CXX`, `SemaCXX`, `SemaTemplate`) agree with clang on which lines are errors.
- **Older editions:** C++98 to C++17 are accepted, but where their rules differ from C++20's, only some of the differences are followed.
- **Standard library:** `v++` uses the system's. Of 81 headers tried with libstdc++ 15 and libc++ 23, every one that clang compiles works in C++17, C++20 and C++23. In C++26 mode, `<ranges>` and headers that include it fail.

### C standards

C89 to C23, with most GNU extensions.

Code that `v++` does not handle is meant to be a compile error that says why. Known exceptions, where it gives wrong code or ignores something silently, are in the [issues labelled `bug`](https://github.com/jdahlin/vroom/issues?q=is%3Aopen+label%3Abug).

<!-- --8<-- [end:standards] -->

### Common options

<!-- --8<-- [start:options] -->

Many options are accepted so that build systems keep working, without doing anything yet. ✅ has the effect it has in clang, 🟡 in part, ⚠️ does nothing and `v++` warns about it, ❌ does nothing and nothing says so.

| Options | | What happens |
| --- | :---: | --- |
| **Debugging** | | |
| `-g`, `-gdwarf-4`, `-gdwarf-5` | ✅ | gdb shows lines, variables, types and backtraces |
| `-g1`, `-gline-tables-only` | 🟡 | the same full debug info as `-g` |
| `-gsplit-dwarf` | ⚠️ | no `.dwo` file |
| `-gz` | ❌ | nothing is compressed |
| **Sanitizers and hardening** | | |
| `-fsanitize=address`, `thread`, `memory`, `leak` | ⚠️ | no checks |
| `-fsanitize=undefined` | ⚠️ | no checks; only `array-bounds` works, in C++ and with `-fsanitize-trap=array-bounds` |
| `-fstack-protector`, `-strong`, `-all` | ✅ | an overflowed buffer stops the program |
| `-ftrivial-auto-var-init=zero` | ✅ | `=pattern` does nothing, with a warning |
| `-fcf-protection` | 🟡 | `branch` only, x86-64 |
| `-fstack-clash-protection`, `-ftrapv`, `-fzero-call-used-regs=` | ⚠️ | |
| `-mbranch-protection=` | ⚠️ | arm64; an error on x86-64 |
| **Optimization** | | |
| `-O0` to `-O3`, `-Oz` | ✅ | `-O3` is `-O2` |
| `-Os` | 🟡 | same size as `-O2` in the samples tried |
| `-march=`, `-mavx2` and similar | ✅ | `-mtune=` changed nothing in the samples tried |
| `-ffast-math` | 🟡 | defines the macros; no faster code in the samples tried |
| `-Ofast` | 🟡 | the same as `-O3`, without `-ffast-math` |
| `-flto`, `-flto=thin` | ⚠️ | writes ordinary objects |
| `-fprofile-generate`, `-fprofile-use=` | ⚠️ | no profile is written or read |
| `-fwrapv`, `-fno-strict-aliasing`, `-fno-builtin` | ✅ | |
| **Instrumentation** | | |
| `--coverage`, `-fprofile-instr-generate`, `-pg` | ⚠️ | no data files |
| `-finstrument-functions` | ✅ | |
| `-ftime-trace`, `-save-temps`, `-emit-llvm` | ⚠️ | no such files; there is no LLVM IR to write |
| **Language** | | |
| `-std=` | ✅ | C89 to C23, C++98 to C++26; see above for what is missing |
| `-fno-exceptions`, `-fno-rtti` | ✅ | |
| `-fopenmp` | ⚠️ | pragmas are ignored and `_OPENMP` is not defined, so programs run on one thread |
| `-fmodules` | ❌ | |
| **Warnings** | | |
| `-Wall`, `-Wextra`, `-Weverything` in C | 🟡 | many of clang's warnings, but not `-Wformat` or `-Wsign-compare` |
| the same in C++ | ❌ | a few warnings that are on by default, and no more with these options |
| `-Werror`, `-Werror=NAME`, `-w` | ✅ | for the warnings there are |
| **Objects and linking** | | |
| `-fPIC`, `-fPIE`, `-shared`, `-static`, `-no-pie` | ✅ | no `-shared` on arm64 Linux |
| `-static-pie` | ⚠️ | makes an ordinary dynamic program |
| `-fvisibility=`, `-ffunction-sections` with `-Wl,--gc-sections` | ✅ | |
| `-fuse-ld=` | ❌ | always vroom's own linker |
| `-fcommon` | ⚠️ | in C; C++ has nothing it applies to |
| `-falign-functions=` | ❌ | |
| **Builds** | | |
| `-MD`, `-MMD`, `-MP`, `-MF`, `@file` | ✅ | |
| `-include-pch` | ✅ | with headers precompiled by `v++` |
| `-MJ`, `-print-file-name=`, `-dumpmachine` | ❌ | the last two fail with an error |

- **The warnings** are clang's group `-Wunused-command-line-argument`: `-Werror` makes them errors, and `-Wno-unused-command-line-argument` or `-Qunused-arguments` turns them off.
- **Unknown options:** most misspelled or unknown `-f` and `-W` options are accepted silently, where clang reports them. An unknown `-m` option is an error on x86-64.
- **How this was checked:** 2026-12-28 on x86-64 Linux, by running small programs or comparing the generated code with and without the option, not by looking at which options the driver knows. arm64 was checked for a few code generation options only, and macOS and Windows not at all.

<!-- --8<-- [end:options] -->

### Programs it builds

<!-- --8<-- [start:programs] -->

Each is a [vcpkg](https://vcpkg.io) port built by `v++` on x86-64 Linux. The results are from the pull request that recorded them. These builds are slow, so CI does not run them.

| Program | Result | Recorded |
| --- | --- | --- |
| Chromium 159, `headless_shell` | builds in full, without source patches (with some of LLVM's binary tools), and loads a test page | [2026-12-26](https://github.com/jdahlin/vroom/pull/1700) |
| Chromium's unit tests: base, net and six smaller | 48,495 pass, 33 fail; 32 of those need IPv6, which the test machine had off | [2026-12-26](https://github.com/jdahlin/vroom/pull/1710) |
| Chromium's `blink_unittests` | 33,970 of 34,146 pass; 88 of the 93 failures are attributed to dictionaries missing from the source archive | [2026-12-27](https://github.com/jdahlin/vroom/pull/1734) |
| WebKit (WPE 2.54.6) | the engine shows a page; JavaScriptCore runs a script | [2026-12-25](https://github.com/jdahlin/vroom/pull/1609) |
| PostgreSQL 18.6 | 663 regression and isolation tests pass, none fail | 2026-12-24 |
| Skia | 2,205 unit tests and 1,064 drawings pass, none fail | 2026-12-24 |
| Skia for wasm32, with SIMD and threads, under Node.js | 2,204 unit tests and 1,064 drawings pass, none fail; one test, which needs an italic system font, is left out | 2026-12-28 |
| FFmpeg 9.1 for wasm32, with SIMD and threads, under Node.js | 687 sample-free tests pass; left out are three that do not depend on the compiler and the groups of one test per pixel and sample format | 2026-12-28 |
| CPython 3.14.11 for wasm32, under Node.js | 21 test files pass (5,933 tests, 498 of them skipped), with modules loaded at run time | 2026-12-28 |
| V8 15.9 (`d8`) | 9,415 of 9,416 `mjsunit` tests pass | [2026-12-23](https://github.com/jdahlin/vroom/pull/1556) |
| FFmpeg 9.1 | 3,001 of 3,002 sample-free tests pass; the last fails with clang too | [2026-12-18](https://github.com/jdahlin/vroom/pull/1462) |
| QEMU 11.1.4, user mode | 118 tests pass | [2026-12-18](https://github.com/jdahlin/vroom/pull/1460) |

The package tests also cover SQLite, Stockfish, OpenTTD, nlohmann/json's tests, zlib, libpng, liblzma and lzo. See [packages/](https://github.com/jdahlin/vroom/tree/main/packages/).

The arm64 Linux kernel compiled and booted Debian in November 2026. That has not been repeated with the current compiler.

<!-- --8<-- [end:programs] -->

### In progress

Open pull requests, not in `main`:

- **Faster code:** straight-line code in vectors ([#1761](https://github.com/jdahlin/vroom/pull/1761))
- **Faster compiles:** `vbuild --share-headers` analyses the headers that C++ files have in common once ([#1759](https://github.com/jdahlin/vroom/pull/1759))
- **WebAssembly:** the wasm32 and wasm64 targets above ([#1732](https://github.com/jdahlin/vroom/pull/1732)); SQLite, Skia, FFmpeg and CPython run; loadable modules work; next is smaller, faster code ([doc/PLAN-wasm.md](doc/PLAN-wasm.md))

The [issues](https://github.com/jdahlin/vroom/issues) have the known defects, and [doc/PLAN-release.md](doc/PLAN-release.md) what 1.0 needs.

## Compared with clang

Against clang 23.1.6 on x86-64 Linux.

<!-- --8<-- [start:comparison] -->

### Compile time

CPU seconds on one core:

| Input | Level | clang | `v++` | Speedup |
| --- | --- | ---: | ---: | ---: |
| SQLite 3.50.4 (C, one file) | `-O0` | 0.68 | 0.38 | **1.8×** |
| | `-O2` | 10.67 | 1.49 | **7.2×** |
| Stockfish 17.1 (C++, 23 files) | `-O0` | 21.9 | 8.8 | **2.5×** |
| | `-O2` | 25.3 | 9.2 | **2.8×** |

### The compiled programs

1.00 is the same as clang at the same level; lower is better.

| | `-O0` | `-O1` | `-O2` |
| --- | ---: | ---: | ---: |
| **Run time**, average of llvm-test-suite programs | 1.00 | 1.16 | 1.22 |
| **Run time**, the middle program | 1.00 | 1.06 | 1.10 |
| Programs within 10% of clang, or faster | 63 of 70 | 59 of 94 | 48 of 95 |
| **Code size**, SQLite | 1.07 | 1.34 | 1.29 |
| **Code size**, Stockfish | 0.99 | 1.94 | 1.83 |

At `-O2` the largest gaps are in matrix and stencil loops, 3 to 4 times slower, and one constant-folding benchmark is 13 times slower. SQLite's `speedtest1` takes about 6% longer than clang's build. Stockfish (SSE4.1) searches roughly 8 to 20% fewer positions per second.

### Compatibility of the binaries

The objects are not byte for byte clang's, but they behave the same and can be linked with clang's.

| | Result |
| --- | --- |
| **Same results** | every benchmark program that both compile prints the same output at all three levels (one prints its own timings, which vary) |
| **Same symbols** | SQLite exports the same 273 symbols, and Stockfish the same 234 non-inline functions |
| **Mixed objects** | Stockfish linked half from `v++` and half from clang objects searches the same number of positions |
| **ABI** | Itanium C++ ABI on Linux and macOS, Microsoft's for the MSVC target |
| **Debug info** | DWARF 2 to 5 with `-g` |

<sub>Measured 2026-12-27 on a Ryzen 7 9700X shared with other work, with the `release` preset. Compile times are the best of 5 runs for SQLite and of 2 for Stockfish. Benchmarks are llvm-test-suite's `SingleSource/Benchmarks`, one run each, in CPU cycles: programs that clang's build finishes within 2 seconds, the average is geometric, and very short ones are not timed. Two C++ programs that `v++` refuses are left out; [#1736](https://github.com/jdahlin/vroom/pull/1736) fixes both.</sub>

<!-- --8<-- [end:comparison] -->

## Optimization

All code goes through VIR, vroom's own intermediate representation in SSA form. The optimizer has 72 passes. Some run more than once, and some only on x86-64.

| Area | What it does | From |
| --- | --- | :---: |
| **Inlining** | small functions; wider limits at `-O2` | `-O1` |
| **Memory** | variables into registers, loads and stores forwarded, merged or removed | `-O1` |
| **Simplification** | constant folding, algebraic rules, value numbering, division by constants as multiplication | `-O1` |
| **Control flow** | branches into conditional moves, jump threading, merged conditions, tail recursion into loops, cold code moved away | `-O1` |
| **Loops** | full unrolling, moving constants, values and loads out, simpler counters, rotation, removing loops without effect | `-O1` |
| **Partial unrolling** | several rounds at a time | `-O2` |
| **Vectorizing** | loops in 128-bit vectors (SSE2, NEON), in 256- and 512-bit ones for 32- and 64-bit elements where `-march=` has them, and pairs of floats | `-O2` |
| **Registers** | allocation with every result checked at compile time, at every level | `-O0` |

- **Levels:** `-O3` does the same as `-O2`. `-Os` is close to `-O2`, and `-Oz` also turns the loop vectorizer off.
- **Missing:** link-time and profile-guided optimization, and automatic vectorizing to 256 or 512 bits. AVX2 and AVX-512 work through intrinsics.
- **Accepted but without effect:** see [Common options](#common-options).

[doc/OPTIMIZATION.md](doc/OPTIMIZATION.md) lists every pass and its option.

## Build and try it

<!-- --8<-- [start:build] -->

You need CMake 3.28 or later, Ninja, Python 3 and a C++23 compiler; clang 23 is what CI mostly uses.

```sh
(cd src && cmake --preset vcc && cmake --build --preset vcc)
export PATH="$PWD/build/linux/src:$PATH"   # build/src on macOS
```

On Linux (x86-64 and arm64) and arm64 macOS, compile and run a program:

```sh
echo 'int main(void) { return 0; }' > foo.c
v++ -O2 foo.c -o foo
./foo
```

On arm64 Linux `v++` links programs but no shared libraries (`-shared`) yet. On the other platforms compile with `-c` and link with the system's linker. `v++ --help` lists the options, and `v++ --explain ID` explains many of the diagnostics. For benchmarks use the `release` preset, which makes a faster compiler. [doc/BUILDING.md](https://github.com/jdahlin/vroom/blob/main/doc/BUILDING.md) has the other presets and options.

<!-- --8<-- [end:build] -->

### Building with vbuild

<!-- --8<-- [start:vbuild] -->

`vbuild` builds what Ninja builds, from the same `build.ninja`, with the compiler in its own process:

```sh
vbuild --share-headers
```

**Header sharing is experimental**, and `vbuild` only chooses headers to share when `--share-headers` asks for it. It analyses the headers that several C++ files have in common once, and compiles each file from there. A file whose result could differ from its own command's is compiled alone. `--verify-shared` compiles every shared file alone as well and compares the two. It needs Linux.

A build ends with a short summary, which `--quiet` leaves out: the wall and CPU time, the largest process, how many files shared headers, what the sharing itself took, and the most frequent reasons why a file did not share. For example, Skia:

```
vbuild: 551 compiles and 0 other commands in 18.8 s, 42.5 s of CPU time; largest process 262 MB
vbuild: headers shared by 451 of 551 compiles, 93 tried and compiled alone
vbuild: sharing took 6 servers, 2.5 s of CPU time, largest 187 MB; 2.7 s more in tries not used
vbuild: not shared because of searched-before (45), altered (18), depends-on (16), included-within (8)
```

Cold builds with six jobs, on a loaded x86-64 machine (vcc at `-O2`, the others at `-O3`):

| Project | Instructions, plain | Shared | Fewer | Wall time | Files that shared |
| --- | ---: | ---: | ---: | ---: | ---: |
| Skia (`libskia`) | 1,199 G | 441 G | **2.7×** | 43 s → 19 s | 451 of 551 |
| Stockfish 17.1 | 85.5 G | 59.9 G | **1.4×** | 3.2 s → 2.4 s | 18 of 23 |
| vcc itself | 3,504 G | 1,312 G | **2.7×** | 87 s → 41 s | 1,003 of 1,210 |

Every object equals the plain compile's. [doc/PLAN-header-sharing.md](https://github.com/jdahlin/vroom/blob/main/doc/PLAN-header-sharing.md) has the rules, more measurements and what is open.

<!-- --8<-- [end:vbuild] -->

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
| CMake | 3.28 or later | the build (presets, workflow presets) |
| Ninja | any recent | the generator the presets name |
| Python 3 | 3.9 or later | generates the builtin tables (`tools/gen-builtin-registrations.py`) |

No LLVM, clang or Linux build is needed.  `cmake --workflow --preset windows` is what CI runs after landing
(`.github/workflows/windows.yml`); the status of the Windows host port is `doc/PLAN-msvc-host.md`.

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

### arm64 Linux

On an arm64 Linux host the commands are the same. On an Apple Silicon Mac, [vm.sh](src/scripts/env/linux/vm.sh) runs them in a Debian 13 virtual machine at native speed (QEMU on the Hypervisor framework; it needs only `brew install qemu`):

```sh
VM=src/scripts/env/linux/vm.sh
$VM up                                                               # the first time also makes the machine
$VM 'cd src && cmake --preset vcc && cmake --build --preset vcc'     # copies the checkout, then builds
$VM src/scripts/fetch-testsuites.sh llvm gcc                         # once: suites some tests read
$VM 'for p in arm64 generic vcc; do build/linux/src/vtest --tests --preset $p -LE "^passes$" -j 8 || exit 1; done'
$VM down
```

That is what the arm64 CI job runs. The VIR pass equivalence tests (`--preset passes`) run on x86-64 in CI; here use `-j 1` for them, as together they need more than the machine's 12 GB. Apple's CPUs have no SVE, so the two SVE programs run in CI only.

For sanitizer builds, use `cmake --build --preset vcc-asan` or `vcc-tsan`. The [contributor notes](AGENTS.md) cover file-by-file builds, fuzzing and the kernel parity tests.

## Continuous integration

Every pull request runs [`premerge`](.github/workflows/premerge.yml), a fast selection: the clang and GCC builds, the generic tests, lint, most arm64 tests, and a compile with MSVC. A change to documentation alone only builds the website. `main` requires the check `required`, which asks for every job the change needs. What has landed runs every test in [`postmerge`](.github/workflows/postmerge.yml) and [`macos`](.github/workflows/macos.yml). Both use one reusable workflow per target:

| Workflow | Runner | What it checks |
| --- | --- | --- |
| [x86](.github/workflows/x86.yml) | ubuntu-24.04 | generic and x86-64 suites, the WebAssembly targets under Node.js, VIR verifier, pass equivalence, ASan, TSan, format and lint |
| [arm64](.github/workflows/arm64.yml) | ubuntu-24.04-arm | the arm64 suites, then the generic and full test lists, natively on arm64 Linux |
| [macos](.github/workflows/macos.yml) | macOS | the arm64 macOS suites, natively, and vcc built by itself |
| [musl](.github/workflows/musl.yml) | ubuntu-24.04 | a musl host |
| [windows](.github/workflows/windows.yml) | windows-2025 | vcc built with MSVC, its tests |
| [msvc](.github/workflows/msvc.yml) | windows-2025 + Linux | the `x86_64-pc-windows-msvc` target: v++ compiled by itself, run on Windows |
| [windows-arm64](.github/workflows/windows-arm64.yml) | windows-11-arm | the `aarch64-pc-windows-msvc` target: C++ programs compiled on Linux, linked and run on Windows on arm64 |
| [nightly](.github/workflows/nightly.yml) | all of them | every program at every level on every target, random programs with new seeds, and the projects of `packages/`; its summary compares with the night before |

Jobs run in the image built by [ci-image](.github/workflows/ci-image.yml) from [.github/ci/Dockerfile](.github/ci/Dockerfile). Latest runs: [actions](https://github.com/jdahlin/vroom/actions).

## Repository layout

| Path | What |
|---|---|
| [src/](src/) | the toolchain, laid out after PostgreSQL's tree |
| `src/frontend/` | the language side: `lex/`, `pp/`, `cplusplus/` (C++), `c/` (C) |
| `src/codegen/`, `src/vir/` | code generation from the AST, and VIR, the SSA IR every level goes through |
| `src/as/`, `src/obj/`, `src/ld/` | assembler, in-memory object, linker |
| `src/diag/` | the diagnostics engine |
| `src/vroom/` | the toolchain as a library: typed compile, link and archive jobs |
| `src/command/` | command lines to those jobs: clang's and GNU ld's |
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
- [PLAN-sema-migration.md](doc/PLAN-sema-migration.md): the rewrite of the C++ analysis
- [SPEC-vir.md](doc/SPEC-vir.md), [OPTIMIZATION.md](doc/OPTIMIZATION.md): the SSA IR and the optimizer
- [doc/README.md](doc/README.md): every document
- [GitHub issues](https://github.com/jdahlin/vroom/issues): what is left before a production compiler

## License

vroom and vcc are released under the [MIT License](LICENSE).

The vendored test suites under `src/test/` keep their own licenses
(for example GPL-3.0 for gcc c-torture and LGPL-2.1 for tcc tests2).
[src/test/README.md](src/test/README.md) lists each suite with
its source and license.
