# Compile speed: 4 to 7 times clang on real projects, and the gap to FTLC

Status (2027-01-01): an overview.  Each step has its own plan or gets one; the steps get an issue each when the owner has agreed.
The order is the owner's.

**Goal**: 4 to 7 times faster than clang on real projects that are built correctly.  FTLC, a compiler with a library of its
own, is the second measure: it shows what is possible, and refuses most of OpenTTD's files.

## Where we are
index-cpp: one C++17 file of 66,000 lines.  One core, billions of user-mode instructions, compiled and linked, FTLC 0.5.10
with its cache off.  The machine was loaded (30 to 39), so instructions are to be trusted before seconds.  FTLC takes `-O2` as `-O3`.

| index-cpp | `-O0` | `-O2` |
|---|---|---|
| GCC 15, libstdc++ | 145.3 | 302.6 |
| clang 23, libc++ | 73.5 | 216.6 |
| `v++`, libc++ | 32.9 | 57.5 |
| `v++`, minimal library, without the link | 11.4 | 33.0 |
| FTLC | 2.9 | 10.3 |

"Minimal" is the throwaway library of [PLAN-std-library.md](PLAN-std-library.md): a best case for ours, not a forecast.

### What is left to FTLC
The same file with the minimal library, one core, billions of cycles.  FTLC runs fewer but slower instructions, so cycles say more:

| | `-O0`: `v++` | FTLC | `-O3`: `v++` | FTLC |
|---|---|---|---|---|
| preprocessing, parsing, analysis | 1.5 | 1.3 | 1.5 | 1.3 |
| all behind it | 3.2 | 0.6 | 13.1 | 6.9 |
| together | 4.7 | 1.9 | 14.6 | 8.1 |

FTLC's split is by its own `--time`, and its total has the link in it.  What `v++` does behind the analysis, by samples, so about:

| | `-O0` | `-O2` |
|---|---|---|
| passes on VIR | 0.8 | 8.9 |
| lowering, with its questions about types | 0.6 | not separated |
| assembly text written and assembled | 0.5 | 0.4 |
| x86-64 instruction selection | 0.4 | 0.8 |
| register allocation and its checker | 0.4 | 0.6 |

## The races
What each kind of build needs is different, so a step is judged by the race it is for.

| Race | Today | Needs |
|---|---|---|
| a project of many files | the seven common headers alone: 273 M instructions with our library, FTLC 11 M.  A small program that uses them, `-O0`: 946 M and 200 M | CS1, CS2, CS4, then CS3, CS6 and CS7.  No threads inside a file: the cores are full |
| one large file, `-O2` and up, six cores | 3.5 s, with `-fvcc-threads=6` 2.2 s, FTLC 0.9 s (wall time) | CS1 and CS5 |
| one large file, `-O0`, six cores | 1.2 s, with `-fvcc-threads=6` 0.9 s, FTLC 0.4 s | CS1, CS3, CS5 and CS6 |
| one large file, one core | 2.4 times FTLC at `-O0`, 1.8 at `-O3` (cycles) | CS3, CS6 and CS7; the hardest, and not aimed for first |

With everything behind the analysis spread evenly over six cores, a large file would take 0.76 s at `-O3` and 0.45 s at `-O0`.
That is a bound, not a forecast.  It needs no threads inside the analysis.

## Steps

### CS1: lean headers of the standard library
[PLAN-std-library.md](PLAN-std-library.md).  Reading and using the library is most of what a library-heavy file costs.  A program that
uses seven headers with ten types, against libc++: front end 5.4 times less, `-O0` 4.5, `-O2` 3.4.

What an image (CS2) cannot give comes first: short chains when a template is used.  Few declarations matter less once there is an
image.  Few macros that the headers depend on matter more: they decide how many compiles one image serves.

*Done when* index-cpp, Stockfish, LLVM and Boost build with it and pass their tests, each measured against libc++, and the speed of
the programs is not worse.

### CS2: an image of the standard library
The analysed headers, mapped instead of read.  It adds to CS1: the same program's front end takes 2,606 M instructions with
libc++ and 486 M with our library.  With an image that cost nothing to load it would be about 1,350 M and 240 M.

Tried on `hack/fast-sema` with libstdc++: a small file went from 118 to 18 ms, index-cpp from 3.77 to 3.57 s.  To design: what an
image is valid for (edition, target, macros, options), common instantiations in it (`string`, `vector<int>`), and who makes it, the
release or the first compile.

The image also ends the second compile of a file that forgot a standard header: every standard name is there from the start, and
`-Wmissing-include` still names the header.  Today index-cpp, which forgets five, is analysed twice: 1.1 of 13.4 G instructions at
`-O0`.  Decided by the owner, 2027-01-01: the image is the answer to that, no other is built meanwhile, and CS1 is finished first.

*Done when* a file that includes the seven headers and uses nothing takes less than twice an empty file, and every object is the
same as without the image.

### CS3: code generation
Less work for each function, by level:

1. **`-O0`: the passes.**  0.8 G cycles, more than all FTLC does behind its analysis.  Which of them pay for themselves there?
2. **`-O0`: no assembly text.**  Instructions are encoded directly; text is written for `-S` alone.  At most 0.5 G.
3. **The allocator's checker** in test builds only: about 2 % at `-O0`.
4. **`-O2`: the passes**, 64 % of all.  `canon_dominated` and `simplify_once` are 10 % alone.  Whether functions are scanned whole
   after small changes is to be looked into first ([PLAN-vir-incremental-canon.md](PLAN-vir-incremental-canon.md),
   [PLAN-vir-passes.md](PLAN-vir-passes.md)).

*Done when* what is behind the analysis takes at most twice FTLC's cycles at `-O0`, and the generated code is no slower.

### CS4: shared headers
The project's own headers, which no image of ours holds: 84 to 92 % of the work of a file in OpenTTD and LLVM is in front of its
own text, the standard library's headers included.  `vbuild --share-headers` is built
([PLAN-header-sharing.md](PLAN-header-sharing.md)) and seldom starts on these two:

- OpenTTD: 0 of 525 files shared more than the `-include` file, since a `#pragma` is in effect at the end of its headers.
- LLVM: 35 of 248 files did; 162 give one reason, `depends-on APInt.h`.

Then it becomes the default ([#2103](https://github.com/jdahlin/vroom/issues/2103)).

*Done when* most files of both share, and the objects are those of a plain build.

### CS5: threads through the whole pipeline
For single large files and the last files of a build.  The same bytes from any number of threads.

| Part | State |
|---|---|
| code generation | on main, `-fvcc-threads=N`, off by default |
| lowering | works on `hack/fast-sema`; sound, since the analysis is finished and only read; to be rewritten for main |
| the instantiated bodies | on `hack/fast-sema`, **not correct**: LLVM's files and FTLC fail |
| bodies written in the unit | unfinished, and open whether ill-formed programs would pass |

1. vbuild gives a compile threads when it has idle cores.
2. Lowering on threads, rewritten, under ThreadSanitizer in CI.
3. Threads inside the analysis only if CS7 leaves a reason, designed for it from the start.  Lean headers leave them less to save.

*Done when* index-cpp at `-O3` takes at most 1.0 s on six cores.

### CS6: lowering
About 0.6 G cycles at `-O0`.  On FTLC's own source it was the largest distance of all phases: 1.7 s against 0.06 s, 28 times.
Much of it asks the analysis the same about types again.  It is work of its own beside CS5: threads share it out, and a build of many
files gains only when it gets less.

*Done when* it takes half of today's cycles on index-cpp and on LLVM's files.

### CS7: what is left in the analysis
With the minimal library it is about 1.2 times FTLC's on index-cpp.  With our own, as it was on 2027-01-01, it is about 3.4 times in
instructions (5.8 against 1.7 G, release build), of which the second compile (CS2) is 1.1 G.  On FTLC's own source it is 4 times (about 4.0 s
against 1.05 s), so code that uses the library less still waits for it.  No function has more than 2 % of the time: what
helps is fewer and smaller records and fewer lookups, not one fix.

Profiled again when CS1 is done, on LLVM's and OpenTTD's files before index-cpp.

## How it is measured
- index-cpp, Stockfish, and a fixed choice of LLVM's and OpenTTD's files.  index-cpp flatters CS1, so it is never the only one.
- Against clang with libc++ and with libstdc++, and FTLC where it compiles the file.
- Instructions and cycles on one core; wall time only for CS2, CS4 and CS5.
- Every step: the projects' own tests pass, and generated code is no slower.
- A step that does not give what its race needs is written down here with its numbers, and left.
