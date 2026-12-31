# Research: the gap to FTLC, and what helps a large project

2026-12-31, branch `hack/fast-sema`, one shared machine (load 3 to 9), so small differences mean nothing.  The question: what
closes the gap, what of it carries over to large projects, and what can be had with correct semantics.

## In short
1. **For a project of many files, share the headers.**  They are 84 to 92 % of the work of a file.  Threads inside a file make
   such a build slower: its cores are full already, and they cost up to 80 % more CPU.
2. **For one huge unit, threads behind the analysis are right and worth it.**  Threads inside the analysis are not correct yet.
3. **For both, less work for each function**: what is left after that is spread evenly, and FTLC does a quarter of it.
4. **Test on real projects first.**  4,810 run tests and index-cpp passed a prototype that OpenTTD, LLVM and FTLC break.

## A large project that both compile: FTLC itself
Its compiler is one unit, `src/unity.cpp`.  FTLC's `-c` writes no machine code (that waits for its link), so only linked builds
compare.  The generated library image is given as a string (see "`#embed`").  Linked, `-static`:

| | v++ | FTLC | |
|---|---|---|---|
| `-O0`, one core | 9.5 s of CPU | 2.5 s | 3.8 times |
| `-O0`, six cores (threads behind the analysis) | 6.5 s | 1.7 s | 3.8 times |
| `-O2`, six cores | 12.1 s | 2.5 s | 4.8 times |
| `-O2`, CPU on six | 30 s | 9 s | 3.3 times |
| memory, `-O0` | 1.4 GB | 1.1 GB | |

clang's `-O0 -c` takes 33 s.  index-cpp, linked: 5.6 times FTLC at `-O0` and 2.3 at `-O2` on one core.  That FTLC has a standard
library of its own explains more of the gap there than here.

Where the `-O0` time goes, one core; v++ by samples, FTLC by `--time` (work of all its threads):

| | v++ | FTLC | difference |
|---|---|---|---|
| parsing and analysis | about 4.0 s | 1.05 s | 3 s |
| lowering | about 1.7 s | 0.06 s | 1.6 s |
| code generation | about 2.6 s | 1.3 s | 1.3 s |
| preprocessing, output and the rest | about 1 s | 0.2 s | 0.8 s |

No function of v++ has more than 1.8 %.

### `#embed`: a defect of main, to be fixed first
With the image embedded as FTLC does it, 14 MB with `#embed`, v++ takes 37 s and 5.3 GB.  Every byte becomes a token, and for each
one `cxx_spelling_location` searches all files, since the byte is in none.  Alone in a file: v++ 4.3 s and 4.4 GB, clang 0.32 s,
FTLC 0.02 s.  An embedded file that initializes an array of a character type should stay one run of bytes.

## Projects of many files
Random files of the vcpkg builds, 40 each, `-O0`, one file at a time, precompiled headers taken as text, CPU seconds:

| | OpenTTD | LLVM |
|---|---|---|
| v++, one thread | 13.3 | 27.7 |
| ... lowering and code generation on six | 14.0 | 29.7 |
| ... and instantiated bodies (step 3) | 24.1 | 38.1, five files wrongly refused |
| clang | 50.5 | 100.9 |
| wall time, one thread / step 3 | 13.5 / 15.1 | 28.1 / 27.1 |
| headers alone, share of the CPU at `-O0` | 90 % (40 files) | 92 % (32 files) |
| ... at `-O2` | 84 % (25) | 91 % (19) |

"Headers alone" is the file cut after its last leading `#include`.  FTLC refuses most of OpenTTD's files, and its times for
the others are of `-c` and say nothing.

So sharing the headers is worth up to 6 to 12 times here, more than anything inside a file.  It is a ceiling: files do not include the
same headers.  Earlier measurements (`RESEARCH-header-sharing.md`): Skia's library in 6.1-6.5 s against 50 s for ninja with clang.

## What is semantically safe
| Technique | State | Why |
|---|---|---|
| Lowering and code generation on threads, writing the object meanwhile | sound; to be rewritten | the analysis is finished and only read.  The FTLC that v++ builds this way writes the same index-cpp at `-O0` as the original |
| `#embed` as bytes, cheaper records, less work in each phase | sound | the same result by a shorter way |
| Repeated functions replayed at `-O0` | sound if the key is complete | the same bytes as without it; a field missing from the key is a miscompile |
| A shared header prefix | sound with a check | a file must not see what it did not include: macros, names, specializations.  The earlier check sent 5-8 % of files back and had holes |
| Instantiated bodies on threads (step 3) | **not correct** | see below |
| Bodies written in the unit, later (step 4) | **not correct**, and a question of rules | a body analysed at the end sees classes completed and specializations declared after it: ill-formed programs may pass.  Names are handled already |
| `std::__and_` and the like answered directly | sound only for the library versions known | knowledge of libstdc++'s internals |

**Step 3 fails on real code.**  FTLC does not link: friend `operator==` functions defined in a class template
(`_Node_iterator_base`) are used and never emitted.  Five of 40 LLVM files are refused ("reading a parameter of a function
whose parameters are not all scalars").  The causes are not found.  The deeper reason is the method: the analysis was not made to be
shared, so each member that was missed is a silent error.  It should not be repaired further as it is.

One thing is open: the FTLC that v++ builds writes another index-cpp at `-O2` than the published binary, the same one with threads,
without, and built at `-O0` or `-O2`.  It was built without FTLC's cache of runtime functions, which is the likely reason, not checked.

## Order proposed
1. `#embed` as one run of bytes, and the two other defects of main found here (`.eh_frame` sorted by insertion, `block_bytes` not
   reset).  Small, sound, each a pull request.
2. **A shared, frozen header prefix**, with the include check from the start.  Judged on whole builds of OpenTTD and LLVM.  Its
   base, tables that are only read with each file's additions beside them, is also what sound threads in the analysis need.
3. Threads behind the analysis, rewritten for main.  `vbuild` gives them only the cores a build leaves idle: the last large files
   and single huge units.
4. Work for each function: lowering (28 times FTLC's), then the analysis.
5. Threads inside the analysis only on top of 2, designed for it, under ThreadSanitizer from the first day.

What can be reached: on huge units, 1 to 3 do not remove the 4 to 5 s on one core in front of lowering, so there the gap to FTLC stays
about 3 to 4 times until 4 or 5 is done.  For projects of many files 2 is the large step.  These are estimates, not measurements.

Every step is held against: FTLC built by v++ and its output compared, OpenTTD's and LLVM's files compared with one thread, and
their own tests.
