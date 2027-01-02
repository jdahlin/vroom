# What vroom is and what it does today

Reviewed 2026-12-24 at main `20d057578a`, module by module, by reading the code; the
numbers and test results are of main `94116f7718` the same day, x86-64 Linux.  "How much was read" at the end says what this
does not cover.  The first commit is from 2026-11-07.  Update this file when a module
gains or loses something a user would notice.

## The goal

A C and C++ toolchain that compiles much faster than clang and gives the same
program: compiler, assembler, linker and build tool, each fast in its own right, with
no clang needed when it runs.  Clang is the reference for behaviour.
[PLAN-release.md](https://github.com/jdahlin/vroom/blob/main/doc/PLAN-release.md) turns that into gates for a 1.0; none is green.

## In one paragraph

`v++` compiles C and C++ to objects for Linux, macOS and Windows on x86-64 and arm64,
and links x86-64 Linux and MinGW-w64 programs itself.  V8, PostgreSQL, SQLite, FFmpeg,
Stockfish and OpenTTD build with it.  Every function goes through one SSA form (VIR)
with its own optimizer, vectorizer and register allocator.  The largest piece of
unfinished work is the C++ semantic analysis, `sema`, which replaced the first one on
2026-12-25.

## Modules

Lines are source lines without tests.

| Module | Lines | What it does | State |
|---|---:|---|---|
| `frontend/lex` | 3,000 | SIMD lexer for C and C++, shared token cache | in use |
| `frontend/pp` | 25,100 | preprocessor for C and C++, header cache | in use |
| `frontend/cplusplus/c` | 50,300 | C89 to C23, GNU extensions | maintained |
| `frontend/cplusplus/parser`, `lexer` | 30,800 | C++ parser written against the standard's grammar | in use |
| `frontend/cplusplus/sema` | 180,500 | C++ analysis and its lowering to VIR; written for C++20 and later | in use |
| `codegen` | 28,900 | the library that every front end builds VIR with (`gen/`), the pass pipeline, data objects, debug information | in use |
| `vir` | 48,400 | VIR: format, verifier, interpreter, passes, register allocator | in use |
| `arch/x64`, `arch/a64` | 33,300 / 23,200 | lowering, assembler, relocations | in use |
| `as`, `obj`, `ld` | 24,500 | GNU assembler syntax, objects, the ELF linker | in use |
| `platform/win`, `platform/darwin` | 11,900 | COFF and PE; Mach-O | in use |
| `vroom`, `command`, `diag` | 28,000 | the toolchain as a library; clang's command line; diagnostics | in use; `vbuild` links without them |
| `bin/vtest` | 64,700 | every test | in use |
| `bin/vbuild` | 4,300 | a ninja that compiles in its own process | prototype to daily use |
| `runtime` | 4,300 | `libvccrt.a` for MinGW | builds only with `-DVCC_WIN64=ON` |

There is no compile server (vccd was removed on 2026-12-14), no direct code emitter
and no pre-IR: older notes and commit messages that name them describe the past.

## Targets

| Target | Objects | Linking by `v++` | Checked by |
|---|---|---|---|
| x86-64 Linux | yes | yes, against glibc and the system's C++ library | CI, and this review |
| arm64 Linux | yes | yes, programs and shared libraries | CI |
| arm64 macOS | yes | yes, programs, dylibs and bundles against the SDK | CI: C, C++ and Rust programs, and `v++` building itself |
| x86-64 Windows, MSVC | yes (#2082, #2083 and #2084 are what is refused) | no (`vlink` takes link.exe's command line) | CI: v++ compiles its own sources and runs there |
| arm64 Windows, MSVC (2026-12-29) | yes, C and C++ with exceptions ([PLAN-win-arm64.md](https://github.com/jdahlin/vroom/blob/main/doc/PLAN-win-arm64.md)) | no (`vlink`) | CI: `cxx/run` programs run on Windows on arm64 |
| x86-64 Windows, MinGW | C; no C++ | yes | by hand only |
| WebAssembly, wasm32 and wasm64, Emscripten (2026-12-27) | yes; C++ exceptions with `-fwasm-exceptions` | no (`vlink` takes wasm-ld's command line, so emcc links with it) | CI: the C and C++ suites under node |

## Languages

**C.**  C89 to C23 and most GNU extensions.  Refused: redefinition of a struct with the
same tag (C23), `_Decimal*`, nested functions, `_Float32/64/128`, blocks.

**C++.**  Written for C++20, the default edition, and later.  Of clang's 1,017 C++20
runs 1,015 agree with clang and 2, both of `SemaCXX/coroutines.cpp`, meet something not
written yet; none is wrong.  An older `-std=` is accepted and mostly analysed by C++20's rules.
What the first analysis did and this one does not is in
[PLAN-sema-migration.md](https://github.com/jdahlin/vroom/blob/main/doc/PLAN-sema-migration.md).

**Missing:** header units (`import <vector>;`; named modules are there,
[PLAN-modules.md](https://github.com/jdahlin/vroom/blob/main/doc/PLAN-modules.md)), contracts, reflection, and all C++ code for MinGW (only
`-fsyntax-only` works there).

**Sizes.**  A translation unit's object data, its assembly text and the C front end's heap are
each limited to 2 GB, and a function to the limits of [VIR](manual/vir/verifier.md#limits);
beyond, the compile ends with an error.  An interpreter loop of 20,000 cases and 500 live
variables at `-O2` uses 60% of the nearest one (extra words); from 512 live variables across a
branch it is the register allocator that refuses the function.

## Optimization

`-O0` to `-O3` all go through VIR; [OPTIMIZATION.md](OPTIMIZATION.md) lists what runs at
each.  C and C++ inline on VIR.  Link-time optimization (`-flto`,
[PLAN-lto.md](https://github.com/jdahlin/vroom/blob/main/doc/PLAN-lto.md)) inlines across files for C, C++ and Rust on ELF targets; there is no
profile-guided optimization, and no sanitizer but
array bounds with a trap.  An option of clang's that would change the result and is not
implemented is a warning (`command/clang-unimplemented.h`), an error under `-Werror`.

## Test results

x86-64 Linux, `94116f7718`:

| Suites | Result |
|---|---|
| C: `vcc` -O0, `gcc` -O2, `tcc` -O2, `gcc-dg` -O0, `gcc-execute` | 570, 1,615, 105 pass; the last two at `20d057578a`: 1,850 and 120 pass, 36 expected failures in `gcc-dg` |
| C++: `cxx-run` -O0 to -O3 | 4,280 pass at each (2026-12-25) |
| C++: `cxx-spec`, `cxx-mangle`, `cxx-mangle-unit`, `cxx-abi` | 590, 15, 45, 23 pass |
| VIR: `vir`, `vir-shape`, `vir-vectorize`, `vir-slots` | 1,523, 84, 4, 44 pass |
| `abi`, `eh`, `bitint`, `x86-intrinsics`, `builtin-consistency` | 44, 43, 76, 2,101, 2 pass; 2 expected failures in `bitint` |
| `vas-obj`, `vlink-opts`, `vlink-dyn` | 226, 79, 48 pass; 1 expected failure in `vas-obj` |
| `diag`, `debug-info` | 919, 20 pass |
| `vtest --check all` | clean |

Not run for this review: arm64, macOS, Windows, the sanitizer builds, fuzzing.

## Real projects

Always through vcpkg ports in `packages/` ([HOWTO-project-bringup.md](https://github.com/jdahlin/vroom/blob/main/doc/HOWTO-project-bringup.md)).

| Project | Result |
|---|---|
| PostgreSQL 18.6 | built at `-O2` with assertions; 663 regression and isolation tests pass (2026-12-24) |
| CPython 3.14.11 | at `-O3`; its `make test`: 49,011 tests pass (2026-12-30), and over 37 programs of pyperformance it is 4% slower than clang's build, and as fast as it with `-flto` (clang's own `-flto` gains 1%) ([PLAN-lto.md](https://github.com/jdahlin/vroom/blob/main/doc/PLAN-lto.md)).  On arm64 macOS (an M4, 2027-01-02, its tests not run, `_ssl` left out by both compilers), over 57 of them: 1.04 times the cycles and 1.05 times the instructions of clang's build |
| LibreOffice 27.2.0.1 | the office without a desktop, Java or Python, and the libraries it bundles, at `-O2`; its `make unitcheck slowcheck`: all 628 test programs of the port pass (2026-12-27) |
| V8 15.9.135 | all 2,079 C++ files; its `mjsunit`: 9,415 of 9,416 (2026-12-23) |
| LLVM 23.1.7's libc++, libc++abi, libunwind | built by `v++` (the `llvm-tests` port's runtimes); no test of their suites fails, libc++'s in its default, C++03 to C++23 and the debug and extensive hardening modes (default: 10,403 pass, 32 expected failures; 2026-12-29) |
| WebKit (WPE 2.54.6) | JavaScriptCore alone and the whole engine; `jsc` runs a script and a headless view shows a page; web-platform-tests started, not yet compared with a clang build (T13a) (2026-12-25) |
| Stockfish 17.1 on arm64 macOS | with its NEON code, not through its port: the same nodes as clang's build, in 1.02 times the cycles and 1.03 times the instructions (2027-01-02) |
| SQLite, FFmpeg, Stockfish, OpenTTD, nlohmann/json | ports exist; not rerun for this review |
| index-cpp (350 C++17 programs in one file of 66,000 lines) | every checksum is right at `-O0` to `-O3` (2026-12-31).  At `-O2`, on one core of a Ryzen 9700X: compiled in 6.1 s and 383 MB (clang 23: 29.8 s, 1,161 MB; GCC 15: 39.3 s, 2,583 MB); run time 1.13 times clang's and 1.09 times GCC's, the geometric mean of one run.  On an M4 (arm64 macOS, 2027-01-02): compiled in 4 s (clang 23: 16 s), run time 1.13 times clang's |
| Daniel Lemire's 13 libraries (simdjson, simdutf, ada, fast_float, CRoaring, ...) | their own tests pass (CRoaring 27, ada 463, simdutf 95), simdjson's but one of 180: it wants `-Wuninitialized`, which C++ does not have (2026-12-27) |
| Skia 2026-11-11 | its `dm` on the CPU: 2,205 unit tests and 1,064 drawings pass (2026-12-24).  Speed against clang at the same level, 485 benchmarks, cycles: 1.07 times at `-O1`; an earlier round gave 0.90 at `-O0` and 1.46 at `-O2` (#1574) |
| Skia for arm64 Linux | the same port cross-compiled with our `<arm_neon.h>`, its `dm` passes under qemu (2026-12-30) |
| Skia for wasm32 | the same port with simd128 and threads, `dm` under node: 2,204 unit tests and 1,064 drawings pass, `LegacyMakeTypeface` left out for want of an italic font (2026-12-27) |

## What is most wrong

The [issues labelled `bug`](https://github.com/jdahlin/vroom/issues?q=is%3Aopen+label%3Abug) have an example each.  Some that give a
wrong result without a message:

- C: a variable-length array in a struct is laid out wrongly (#1928).
- C: a store that only changes the type of the bytes disappears (#2057).
- `\x{42}` in a C string gives the wrong characters (#1926).

## Decisions that are open

- Whether precompiled headers (no gain, no test) stay.
- The gates of 1.0 for C++ and for the speed of compiled programs.  The goal set for
  the latter, at most 1.05 times clang `-O2` on SQLite's `speedtest1`, is not reached.
- Whether an unknown option is a warning or an error.

[DECISIONS.md](https://github.com/jdahlin/vroom/blob/main/doc/DECISIONS.md) has what is decided.

## How much was read

Five reviewers and the author of this page read the code; the findings were reproduced with small inputs unless
the issue says "read in the source".  The tree is about 680,000 lines, and most of it was not read line by line:

| Area | Read | Only searched or probed |
|---|---|---|
| VIR format, verifier, alias analysis, inliner, slot colouring, pass pipeline, about half the passes | yes | vectorizer, unrolling, slot promotion, vector elements, aggregate copies: headers only |
| register allocator, `codegen/rec`, arm64 and x86-64 lowering | function lists; x86-64's `function.cpp` | the rest |
| `sema`, C front end, preprocessor, driver, diagnostics | the core files and what findings led to | the rest of each module |
| C++: driver, pragmas, lexer, parser core | yes | parser for expressions, classes and templates |
| C++: the first analysis (`vir-build`, `abi/itanium`, `emit`), since deleted | little | refusals, callers and behaviour on small programs |
| ELF linker input, symbols, relocations; ELF and Mach-O writers; `port`; test registration | yes | linker scripts, section GC, layout, thunks |
| PE and Mach-O linkers, COFF writer, `vbuild`, `vtest`, CI workflows | in part | the rest |
| assemblers | no | 42 small inputs on x86-64 |
| runtime library, `src/tools`, the port files in `packages/` | no | |
