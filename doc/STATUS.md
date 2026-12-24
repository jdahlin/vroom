# What vroom is and what it does today

Reviewed 2026-12-24 at main `20d057578a`, module by module, by reading the code; the
numbers and test results are of main `94116f7718` the same day, x86-64 Linux.  "How much was read" at the end says what this
does not cover.  The first commit is from 2026-11-07.  Update this file when a module
gains or loses something a user would notice.

## The goal

A C and C++ toolchain that compiles much faster than clang and gives the same
program: compiler, assembler, linker and build tool, each fast in its own right, with
no clang needed when it runs.  Clang is the reference for behaviour.
[PLAN-release.md](PLAN-release.md) turns that into gates for a 1.0; none is green.

## In one paragraph

`v++` compiles C and C++ to objects for Linux, macOS and Windows on x86-64 and arm64,
and links x86-64 Linux and MinGW-w64 programs itself.  V8, PostgreSQL, SQLite, FFmpeg,
Stockfish and OpenTTD build with it.  Every function goes through one SSA form (VIR)
with its own optimizer, vectorizer and register allocator.  The largest piece of
unfinished work is the C++ semantic analysis: a second one, `sema2`, is to replace the
first, and today both are in the tree.

## Modules

Lines are source lines without tests.

| Module | Lines | What it does | State |
|---|---:|---|---|
| `frontend/lex` | 3,000 | SIMD lexer for C and C++, shared token cache | in use |
| `frontend/pp` | 25,100 | preprocessor for C and C++, header cache | in use |
| `frontend/c` | 50,300 | C89 to C23, GNU extensions | maintained |
| `frontend/cplusplus/parser`, `lexer` | 30,800 | C++ parser written against the standard's grammar | in use |
| `frontend/cplusplus/sema` | 145,700 | the first C++ analysis, C++98 to C++26 | the default; to be replaced |
| `frontend/cplusplus/sema2` | 172,700 | the second, with its own lowering; C++20 and later | `-fsema2` |
| `frontend/cplusplus/{vir-build,emit}` | 27,500 | the first analysis's code and data | goes with it |
| `frontend/cplusplus/abi` | 10,400 | Itanium and Microsoft names and layouts | in use |
| `codegen/walk`, `codegen/vir` | 26,900 | C's walker; the VIR builder and pass pipeline | in use |
| `vir` | 48,400 | VIR: format, verifier, interpreter, passes, register allocator | in use |
| `arch/x64`, `arch/a64` | 33,300 / 23,200 | lowering, assembler, relocations | in use |
| `as`, `obj`, `ld` | 24,500 | GNU assembler syntax, objects, the ELF linker | in use |
| `platform/win`, `platform/darwin` | 11,900 | COFF and PE; Mach-O | in use |
| `driver`, `diag` | 15,000 | clang's command line; diagnostics | in use |
| `bin/vtest` | 64,700 | every test | in use |
| `bin/vbuild` | 4,300 | a ninja that compiles in its own process | prototype to daily use |
| `runtime` | 4,300 | `libvccrt.a` for MinGW | builds only with `-DVCC_WIN64=ON` |

There is no compile server (vccd was removed on 2026-12-14), no direct code emitter
and no pre-IR: older notes and commit messages that name them describe the past.

## Targets

| Target | Objects | Linking by `v++` | Checked by |
|---|---|---|---|
| x86-64 Linux | yes | yes, against glibc and the system's C++ library | CI, and this review |
| arm64 Linux | yes | no (`vlink` links it; the driver has no step) | CI |
| arm64 macOS | yes | no | CI (not a required check) |
| x86-64 Windows, MSVC | yes | no (`vlink` takes link.exe's command line) | only a header check in CI; the build and run jobs are off |
| x86-64 Windows, MinGW | yes | yes | by hand only |

## Languages

**C.**  C89 to C23 and most GNU extensions.  Refused: redefinition of a struct with the
same tag (C23), `_Decimal*`, nested functions, `_Float32/64/128`, blocks.

**C++, the default analysis.**  On clang's own tests, declarations judged as clang
judges them, by `-std=`:

| | runs | agree | refused as unsupported | we reject | we accept | not parsed |
|---|---:|---:|---:|---:|---:|---:|
| C++98 | 617 | 10,602 | 24 | 24 | 504 | 392 |
| C++11 | 1,115 | 29,584 | 936 | 116 | 1,113 | 786 |
| C++17 | 1,517 | 26,372 | 2,149 | 90 | 1,214 | 1,083 |
| C++20 | 978 | 28,295 | 2,101 | 84 | 874 | 605 |
| C++23 | 224 | 9,612 | 807 | 37 | 300 | 298 |
| C++26 | 181 | 7,776 | 1,129 | 31 | 261 | 626 |

"We accept" is the column to read: programs clang rejects and vcc does not.

**C++, `sema2`.**  Of clang's 1,017 C++20 runs 950 agree, 43 meet something not
written yet and 24 are not parsed; none is wrong.  Of our 3,760 C++20 programs 3,759
compile and run (`static-local-of-uncalled-function` is refused).  It does not stand alone yet: no debug information, no edition below
C++20.  The list is in
[PLAN-sema2-migration.md](PLAN-sema2-migration.md), "Switching".

**In neither analysis:** importing a module or header unit and code for a module unit (sema2 parses and checks a module unit, the default analysis refuses it), code for coroutines, contracts, reflection.
`std::format` and `std::println` compile with `sema2` only.

## Optimization

`-O0` to `-O3` all go through VIR; [OPTIMIZATION.md](OPTIMIZATION.md) lists what runs at
each.  C inlines in its walker, C++ on VIR.  There is no link-time or profile-guided
optimization of compiled programs, and `-fsanitize=` is accepted and ignored.

## Test results

x86-64 Linux, `94116f7718`:

| Suites | Result |
|---|---|
| C: `vcc` -O0, `gcc` -O2, `tcc` -O2, `gcc-dg` -O0, `gcc-execute` | 570, 1,615, 105 pass; the last two at `20d057578a`: 1,850 and 120 pass, 36 expected failures in `gcc-dg` |
| C++: `cxx-run` -O0 and -O2 | 3,873 and 3,883 pass; 10 expected failures at -O0 |
| C++: `cxx-spec`, `cxx-mangle`, `cxx-mangle-unit`, `cxx-abi` | 590, 15, 45, 23 pass |
| C++: `cxx-sema` | 4,955 as recorded (the record includes disagreements with clang, above) |
| `sema2-programs`, `sema2-run` -O2, `sema2-claims` | 3,759, 3,759, 4,802 pass; 1 program refused, as recorded |
| `sema2-run` -O0 | **25 of 3,759 fail**: symbols differ from clang's.  Not in CI |
| VIR: `vir`, `vir-shape`, `vir-vectorize`, `vir-slots` | 1,523, 84, 4, 44 pass |
| `abi`, `eh`, `bitint`, `x86-intrinsics`, `builtin-consistency` | 44, 43, 76, 2,101, 2 pass; 2 expected failures in `bitint` |
| `vas-obj`, `vlink-opts`, `vlink-dyn` | 226, 79, 48 pass; 1 expected failure in `vas-obj` |
| `diag`, `debug-info` | 823, 20 pass |
| `vtest --check all` | clean |

Not run for this review: arm64, macOS, Windows, the sanitizer builds, fuzzing.

## Real projects

Always through vcpkg ports in `packages/` ([HOWTO-project-bringup.md](HOWTO-project-bringup.md)).

| Project | Result |
|---|---|
| PostgreSQL 18.6 | built at `-O2` with assertions; 663 regression and isolation tests pass (2026-12-24) |
| V8 15.9.135 | all 2,079 C++ files with `sema2`; its `mjsunit`: 9,415 of 9,416 (2026-12-23) |
| SQLite, FFmpeg, Stockfish, OpenTTD, nlohmann/json | ports exist; not rerun for this review |
| Skia 2026-11-11 | its `dm` on the CPU: 2,205 unit tests and 1,064 drawings pass (2026-12-24).  Speed against clang at the same level, 485 benchmarks, cycles: 1.07 times at `-O1`; an earlier round gave 0.90 at `-O0` and 1.46 at `-O2` (#1574) |

## What is most wrong

All in [TODO.md](../TODO.md), "Review of 2026-12-24", with where and how each was
confirmed.  First the ones that give a wrong result without a message
(#1580 fixes 1 to 3):

1. `v++ -c a.c b.c` compiles only the last file and reports success.
2. Linking for a target without a link step writes preprocessed text as the program.
3. An unknown architecture gives an arm64 object.
4. `#embed` with a long `prefix()` or `suffix()` gives a wrong array.
5. The x86-64 assembler cuts immediates and displacements that do not fit; `vlink` makes a program that uses `ifunc`
   print garbage.
6. C++ ignores `#pragma GCC visibility`, `#pragma weak` and `#pragma redefine_extname`.
7. `sema2`: a valid program does not link when a template's operator is first used by a
   defaulted comparison.
8. Wrong values in the debugger at `-O2 -g` after one arithmetic rewrite.

Then valid programs that are refused, slow paths, and dead code.

## Decisions that are open

- When `sema2` becomes the default, and whether C++11 to C++17 move to it or keep the
  first analysis in the tree.  New rules go into `sema2`; a bug that the default has
  too is fixed in both until then.
- Whether declaration replay (4,500 lines, off) and precompiled headers (no gain, no
  test) stay.
- The gates of 1.0 for C++ and for the speed of compiled programs.  The goal set for
  the latter, at most 1.05 times clang `-O2` on SQLite's `speedtest1`, is not reached.
- Whether an unknown option is a warning or an error.

[DECISIONS.md](DECISIONS.md) has what is decided.

## How much was read

Five reviewers and the author of this page read the code; the findings above were reproduced with small inputs unless
TODO.md says "by reading".  The tree is about 680,000 lines, and most of it was not read line by line:

| Area | Read | Only searched or probed |
|---|---|---|
| VIR format, verifier, alias analysis, inliner, slot colouring, pass pipeline, about half the passes | yes | vectorizer, unrolling, slot promotion, vector elements, aggregate copies: headers only |
| register allocator, C's walker, `codegen/opt` and `rec`, arm64 and x86-64 lowering | function lists; x86-64's `function.cpp` | the rest |
| `sema2`, C front end, preprocessor, driver, diagnostics | the core files and what findings led to | the rest of each module |
| C++: driver, pragmas, lexer, parser core | yes | parser for expressions, classes and templates |
| C++: `sema`, `vir-build`, `abi/itanium`, `emit` | little | refusals, callers and behaviour on small programs |
| ELF linker input, symbols, relocations; ELF and Mach-O writers; `port`; test registration | yes | linker scripts, section GC, layout, thunks |
| PE and Mach-O linkers, COFF writer, `vbuild`, `vtest`, CI workflows | in part | the rest |
| assemblers | no | 42 small inputs on x86-64 |
| runtime library, `src/tools`, the port files in `packages/` | no | |
