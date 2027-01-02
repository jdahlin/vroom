# Programs it builds

These programs were built by `v++` and then ran their own tests. If yours is of the same kind, there's a fair chance that it works too. The results are from December 2026, on x86-64 Linux unless the table says otherwise.

| Program | Result |
| --- | --- |
| Chromium 159, without a window (`headless_shell`) | loads a page; 48,495 of 48,528 unit tests pass for the network and base libraries and six smaller ones |
| Chromium's page engine, Blink | 33,970 of 34,146 unit tests pass |
| WebKit 2.54.6 (WPE) | shows a page and runs JavaScript |
| V8 15.9 | 9,415 of 9,416 tests pass |
| LibreOffice 27.2 | all 628 test programs pass; built without a desktop, Java, and Python |
| LLVM and clang 23.1.7 | all but 4 of about 188,000 tests pass |
| PostgreSQL 18.6 | all 663 tests pass |
| Boost (`develop`, 2027-01-02) | on x86-64, all tests pass in 149 of the 162 test directories that have tests there; clang fails the same tests in 12 of the others, and one needs the headers of Python |
| Skia | all 2,205 unit tests and 1,064 drawings pass |
| FFmpeg 9.1 | 3,001 of 3,002 tests pass; clang fails the last one too |
| QEMU 11.1.4, for running single programs | all 118 tests pass |

SQLite, Stockfish, OpenTTD, zlib, libpng, and a dozen C++ libraries such as simdjson and fmt also build.

Some of them have been built for [WebAssembly](platforms/webassembly.md), and run under Node.js:

| Program | Result |
| --- | --- |
| Skia | all but one of the unit tests pass, and all drawings; the last one needs a font that isn't there |
| FFmpeg 9.1 | 687 tests pass, and some groups were left out |
| CPython 3.14 | 21 test files pass |

Many of Chromium's failures come from the setup and not from `v++`. Of the 33 in the network and base tests, 32 need IPv6, which that computer had off, and most of Blink's need dictionaries that aren't in the source package.

## Build one yourself

Each program is a port for [vcpkg](https://vcpkg.io), in the directory [`packages/ports`](https://github.com/jdahlin/vroom/tree/main/packages/ports). The port has the options and patches it needs, which can help you when you set up a similar project. The large ones take hours.

[Bringing a project up](https://github.com/jdahlin/vroom/blob/main/doc/HOWTO-project-bringup.md) says how to do the same with another program.
