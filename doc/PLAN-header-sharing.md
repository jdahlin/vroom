# Header sharing in vbuild

Open steps with an issue: [#2103](https://github.com/jdahlin/vroom/issues/2103), [#2202](https://github.com/jdahlin/vroom/issues/2202).

Status (2027-01-01): built (HS0-HS5).  The generic CI suite verifies shared compiles.  Why it is
made this way and not another is [RESEARCH-header-sharing.md](RESEARCH-header-sharing.md); the
design before it, deleted, is [PLAN-cxx-prefix.md](PLAN-cxx-prefix.md).

vbuild analyses the headers that a group of compiles have in common once, and forks a process
per file from there.  A cold Skia build (551 files) takes a quarter of the instructions.

## Rules

1. **The result is the command's own.**  The object, the depfile and what is printed are byte
   for byte those of the command run alone.  A compile that can not show it is a *miss*: what it
   wrote is removed and the command runs alone.  A miss costs time and never changes a result.
2. **Nothing in the build changes.**  No header list, no project name, no option of the
   compiler.  It is asked for with `vbuild --share-headers`; without that, only compiles whose
   command names an `-include` file of its own share, and that one.  Those are not held against
   the table below: each of them reads that file first, before its own text, so whatever the file
   leaves is what the command alone has too, and the fork is where the command itself would be.
   With `--share-headers` such a group has a second server, with the headers vbuild chooses
   behind that file: those are held against the table, and a compile that misses there is tried on
   the first server (`shared-own` in the report).  The unit begins there with the lines that the
   command's `-include-pch` and `-include` stand for, as the driver has them
   (`BoundaryFiles::includes`).
   What does not carry over (`__DATE__`, `__COUNTER__`, a `#pragma` in effect but for
   `#pragma diagnostic`, a file changed since) ends the server as below.  `vbuild_prefix = none` in a
   manifest excludes that edge even with explicit `-include`. `--no-share-headers` disables all
   sharing regardless of option order. `vbuild_prefix = FILE` names the file to share.
3. **One mechanism**: a fork.  No table is shared between threads, and nothing lists the state
   of the analysis.  A host without fork shares nothing.
4. **vbuild decides, the front end tells.**  Every rule is in `src/bin/vbuild/`.  The front end
   reports facts through one interface, and a compile without a listener tests a null pointer.

## How a group is compiled

1. `build.cpp` (`find_groups`) puts wanted C++ compiles with the same command, less the file's
   own names, in a group.  A command that no other file has joins the largest group it differs
   from in `-D` only; `-U`, function-like macros, macros defined twice and reserved names keep
   commands apart.
2. When a second file of a group waits, `choose-prefix.cpp` chooses the headers: those that the
   sources and the project's headers include, read off the text.  Text does not tell which
   conditions hold, so a few compiles are asked: four per header, from the last build's log or
   with `-M`, all in one process (`--compile-each`).  The file has the headers in the order the
   sources reach them: of two headers, the one that more of the sources have first is first.  Left out: a header that few sources reach, one that includes a file
   which is read again behind its guard, one that does not compile there.  A syntax error in the
   file is reported at the boundary, and the choice goes on without the header that has it.
3. `boundary-server.cpp` runs the group's command with that file as `-include`.  The front end
   analyses it and calls back before it opens the main file
   (`vroom/header-boundary.h`).  The server then reads jobs from a socket and forks for
   each; the child takes the job's names and `-D` differences and goes on with the compile.
4. In the child `unit-watch.cpp` holds what the front end tells against the rules below.  The
   first that does not hold ends the child.

The server ends when a file it read or looked for changed (device, inode, size, time; a
directory's time for one that was not there, and each link that leads to no file), when it has a thread, when the headers use
`__DATE__`, `__TIME__`, `__TIMESTAMP__`, `__BASE_FILE__` or `__COUNTER__`, and when they leave a
`#pragma` in effect (not `#pragma diagnostic`, see below).  C and C++ commands have no server in common; C is compiled as before.

`-d report=FILE` says for each compile `shared`, `missed` (with the reason and the file),
`shared-own`, `failed` or `no-server`.

A server or a child that dies, or takes longer than `--shared-time-limit=SECONDS` (300), is no
result: its compiles run alone (`failed`, reason `ended`).  Each ends itself then; one that does
not, being stopped (SIGSTOP), is killed by vbuild 2 seconds later.

`--verify-shared` runs each shared command alone as well and compares the exit status, what was
printed, the object and the depfile; a difference fails the build and keeps both copies.  It
compares nothing of an output that is no regular file (`-MF /dev/null`).  v++ writes no `.dwo`,
so there is none to compare.

## What makes a compile a miss

The interface is `PrefixWatch` in `include/frontend/cplusplus/prefix-fact.h`.  A file is
*reached* when the unit includes it, itself or through a reached file.

| Reason in the report | The unit |
|---|---|
| `macro` | reads a macro as another than it was when the shared file was read, or uses the guard of a file it has not reached |
| `included-after-macros` | defined a macro, which no shared file defines, whose name is in the text of a header it includes later |
| `included-within` | includes a shared file with something else in effect around it than where it was read |
| `depends-on` | uses a declaration, definition or default argument of a file not reached by then, or finds a function that an unreached file's hides |
| `altered` | uses an entity that an unreached file gave an attribute, `inline`, an explicit instantiation or a specialization |
| `searched-before` | gives a name, a definition or a specialization to a shared file that searched for it and did not have it when that was analysed |
| `found-since` | declares a function that a lookup made for the headers would have found |
| `printed` | prints anything |
| `failed` | does not compile in the child |

**Macros are the unit's own.**  The preprocessor records what each shared file read, defined
and included, in order.  At the boundary the macros go back to what they were before; when the
unit reaches a file, its record is replayed and each read compared
(`frontend/pp/translation-unit.cpp`).  A read is any name met in a line that was not skipped, a
macro or not: a header read before another's `#define long int` is not that of a unit which
includes the two the other way.  A `#define` that would replace another macro of the unit's is
a miss too: alone it is a warning.  The depfile's entries come out in the unit's order.  Of
an `#ifndef X`, `typedef`, `#define X` that several files have, each file's is run
(`PrefixDeclaredOnce`), so whichever the unit reaches declares it.  One in a namespace declares
another name: then a unit with the macro defined before is a miss.  The name of a function-like
macro with no `(` behind it is no use of the macro, and its definition is not compared.

**What is around an `#include`.**  Pragmas and what their pops would give back, pushed macros, open
braces and language linkage, a declaration begun, the system-header state: `prefix-fact.h` lists
all that the front end carries into a file and how each is compared, with where the file was read
or, below another shared file, where that one included it.  A shared file that does not leave it as
it found it ends the server.  Linkage counts only for a file with a function or a variable: glibc's
`bits/` headers of typedefs are included both ways, and counting it for all left 230 files of
Skia's 551 shared instead of 503.  In the same way visibility counts only for a file that declares
something with one, not for typedefs and macros.  What a file declares is told by its own tokens, not by those
of the files it includes.  A file's path counts when it names it: `__FILE__`, and `source_location` where
something reads the name.

**`#pragma diagnostic`.**  Two places keep it, the preprocessor by location and the front end by
token.  Both go back to the command line's state at the boundary, and the unit has a file's pragmas
from where it reaches the file, so a header that leaves one in effect does not end the server.  A
system header is a miss only when what was in effect around it could change what it reports.

**A file of macros alone.**  libstdc++'s `bits/version.h` has no guard, makes no token and defines
what is not defined by then.  When what such a file read is not the unit's, the unit reads it again
instead of having its record replayed.

**What an answer leans on.**  The headers' own analysis is checked too: for each file the unit
reaches, what its declarations asked must hold with what the unit has reached by then.  So must
what is behind an answer that the analysis keeps (an instantiation, a satisfied constraint), at
each use of it, or where it was made when that is later.  What is asked only to judge a candidate function counts if the unit has the
candidate.

**What a search did not find.**  A shared file may be analysed before another of them, or before
what the unit has, and find less than it would in the unit's order.  The analysis tells each search
in a namespace, for a definition, for partial specializations or for using-directives (`lacks`), and
each thing that adds to one (`gains`).  vbuild compares the two orders, the shared file's and the
unit's: something that the unit has before the search and the shared file had after it is a miss.
A coarser form of this left 0 of Stockfish's 23 files shared, so a search is told with what it was
made for, and only what may answer it counts (`Context::may_match`): the number of arguments, their
types where the parameter's can be compared, the template arguments that are written, the scope
where the lookup ended.  When that is not known, it counts.  A constexpr function, a variable or an
array's bound that the unit gives is told the same way.  A question whether there is *any*
function of a name is settled by the first one found, and nothing added later matters to it.

**Early lookups.**  The headers' templates are defined at the boundary and not at the end of the
unit ([temp.point]/7), where the unit's own declarations would be seen.  Each lookup made then is
kept, with its operands, a call's too, and asked again at the end: `<fstream>`'s `swap` is nothing
to a call with two of the headers' own classes.

**Hiding.**  A function of an unreached file may end a lookup before it gets to one that the
unit alone would find.  Only what the operands may call counts: by the number of parameters, an
enumeration's own type, and a parameter `X<T>` that takes only an `X` or a class derived from one
([temp.deduct.call]/4).

**Order.**  Emission, dynamic initialization and the numbers of lambdas and of unnamed entities
follow the unit's order of declarations and not the shared file's (`unit_order`, `precedes`).  A
class that the unit declares and only an unreached file defines has no members there, and a
visibility that only an unreached file asks for counts for none of the unit's symbols.

## Verifying accepted jobs

`vbuild --verify-shared` runs each accepted command again in a separate process without a server.
It does not enable sharing or rebuild clean edges. Use `--share-headers --verify-shared` on a
clean build to check automatic selection too. `--verify-shared=N%` samples by a stable hash of
the first output path (0 to 100). The same paths are checked regardless of scheduling.

The verifier moves the shared object and optional depfile aside beside their destinations so
the ordinary compile sees exactly the original command and filenames. It compares exit status,
combined diagnostics and both files byte for byte. On success it keeps the standalone files
and marks the shared row `verified` in the report's reason column. Times include both runs.
A difference fails the edge and reports the paths to both sets of available files under
`.vbuild-verify-*`. Use regular files for outputs. Interruption can leave verification
directories behind.

## Tests

- `vtest vbuild-boundary`: 160 builds of `src/test/vbuild/boundary` and `cxx/run`; 119 are one
  file each, `cases/NAME.txt`, mostly an order of headers and unit.  Each compile
  is run alone and by vbuild with full verification, including the grouped `cxx/run` cases; object, depfile and output must be equal, and each file states what
  it is to be (`shared`, `missed`, ...).  One that is to share and does not compile alone fails.  Nearly every rule above has a file that is a miss and
  one beside it that is not.
- `vtest cxx-boundary`: the stop itself, without vbuild.
- By hand, after a change of a rule: the projects below, every object and depfile compared.  OpenTTD found two wrong objects
  that no test had.

## Numbers

2026-12-28, x86-64, six cores, `-j 6`, libc++ and `-O3` (vcc: libstdc++ and `-O2`), a cold build on
main of that day, `instructions:u`.  The machine was loaded (load 12), so instructions first.  Every object and
depfile is equal.

| | Plain | Shared | Files that shared |
|---|---:|---:|---:|
| Skia, `libskia` | 1,199 G | **441 G** | 451 of 551 (82 %) |
| Skia, `dm` | not measured | 3,137 G | 1,158 of 1,787 (65 %) |
| Stockfish 17.1 | 85.5 G | **59.9 G** | 18 of 23 |
| vcc itself (`v++`, `vlink`, `vtest`, `vbuild`) | 3,504 G | **1,312 G** | 1,003 of 1,210 (83 %) |

2027-01-01, three projects at `-O0`, `-j 6`, libstdc++, wall time of one cold build each.  Every
object is the plain build's (but OpenTTD's `rev.cpp`, which has its own time of day in it).

| | Plain | `--share-headers` | On the chosen headers | On the command's own `-include` | Alone |
|---|---:|---:|---:|---:|---:|
| OpenTTD | 48.6 s | **42 s** | 159 of 525 | 336 | 27 |
| LLVM, `lib/Analysis` | 38.4 s | **23.1 s** | 161 of 248 | 55 | 27 |
| HarfBuzz | **8.6 s** | 14.3 s | 29 of 98 | 0 | 67 |

Before this round no file of OpenTTD's or LLVM's shared the chosen headers.  The times are from
before the last corrections, which changed no count; later runs on a loaded machine (load 13 to 29)
are not comparable.  In those the default, which shares a command's own `-include` alone, took as
long as `--share-headers` or less for OpenTTD and LLVM: both are built with a precompiled header of
their own, and the headers vbuild chooses add little to it.  HarfBuzz has none, and is slower with
the option than without.

`dm` was measured before headers were shared behind a command's own `-include`.  vcc was built with
the fixes that let `v++` build it on Linux, which are not on main yet.  26 of its 1,003 share only
their module's precompiled header, which is all that shared before: that took 2,397 G.  Its Rust
files shared nothing until their module had such a header: each read `<stdio.h>`, `<wchar.h>` and
`<stdint.h>` in an order of its own, and glibc's declarations go by it.  59 of `vtest`'s files are
misses for the same reason (`<fcntl.h>` and `<sys/stat.h>`).

Until the searches were told (`searched-before`) these were 315, 1,828 and 52.1 G, with 503, 1,541
and 21 files shared: some of those could have had another object than their own command's in another
order of the same headers.  Wall time of a cold Skia, with two of the six cores taken by other
work: 11.2 s shared, 23.2 s plain.

Time and memory before that rule, the median of three runs, all processes counted (the
children too, which no `getrusage` of the build sees: from the cgroup's `cpu.stat` and `perf`):

| | Skia plain | Skia shared | Stockfish plain | Stockfish shared |
|---|---:|---:|---:|---:|
| User CPU, s | 97.5 | **26.4** | 6.7 | **4.3** |
| System CPU, s | 13.6 | **5.6** | 1.2 | **0.8** |
| Minor page faults | 10.1 M | **2.6 M** | 0.54 M | **0.28 M** |
| Wall, s | 31.2 | **11.3** | 2.7 | **2.0** |
| Peak PSS, all processes, MB | **445** | 575 | 510 | **457** |

Private dirty memory of a process, its largest as sampled from `/proc` every 5 ms or more, so a
short one's peak may be missed (MB; one run):

| | Skia median | Skia p90 | Skia max | Stockfish median | Stockfish max |
|---|---:|---:|---:|---:|---:|
| A plain compile | 63 | 78 | 123 | 77 | 190 |
| A forked child | **9** | 18 | 81 | **24** | 184 |
| A server (Skia has five, Stockfish one) | 88 | | 144 | 82 | 82 |

The servers, which stay until their group is done, are what makes Skia's total larger than the
plain build's.

A compile that shares nothing, against main: the front end +0.33 % on ten standard headers
(1,793.8 to 1,799.7 M), none on an empty file (budget: +0.5 %).

(Until the review these were 299, 1,780 and 49.5 G.  They were taken with a change to what is
measured for inlining that is not in this branch; it also changes the object of `SkBitmap`.)

Taking the server's freed memory from its heap before the forks was tried and removed: no
difference in memory, page faults or instructions.

Wall time of a cold Skia at a lower load (8 to 9), the day before: 6.2, 6.3 and 6.5 s shared, 18.8 s
plain (one run).  Clang 23 under ninja took 38.7 s earlier the same day, so this is about six
times clang; the goal of ten (3.9 s) is not reached.

The last round of checks (a review that looked for wrong results) costs Skia 5 %: 516 files
shared before it, one of them with a wrong object.

Skia's 104 others: a function or class that `SkSLFunctionDeclaration.h` searched for before
`SkSLType.h` 16, `SkSLContext.h` used and not reached 10, `abs` searched for by `SkPoint.h` 7,
`SkScalerContext.h` 7, `SkSwizzlePriv.h` altered by another file 6, and causes of five files or fewer.

Measured and not built, so that it is not tried again: lexed tokens in shared memory (at most
2 %); compiled functions kept between files (0.47 of 4.6 MB of code); 2 MB pages; one group for
all commands that differ in `-D` (`SKIA_IMPLEMENTATION` is read by every file); every header a
source has instead of those that ten have (495 shared for 513).

## Where the code is

| | |
|---|---|
| `src/bin/vbuild/` | the server and the jobs, the choice, the rules; about 2,500 lines |
| `src/frontend/pp/translation-unit.cpp` | the record and replay of macros and includes, 900 |
| `src/frontend/cplusplus/`, `src/vroom/` | the stop, and the calls that tell a fact, 2,100 |

The front end's part is larger than was wanted.  What is in it has to be: the replay needs the
preprocessor's tables, and only the analysis knows what it looked up.

## Open

- **Choosing is asked for** (`--share-headers`) since the review of 2026-12-27: a fact that the
  front end does not tell is a wrong object that nothing reports, and that review found two such
  places. Keep it opt-in while collecting verification results on larger builds.
- HarfBuzz: 45 files are `searched-before` by `hb-subset-accelerator.hh`, where `hb_face_t` is not
  defined in the shared order and is in the unit's, and 9 by `hb-ot-shape.hh` (`hb_set_t`).  A class
  whose definition brings no base and no friend could not change what argument-dependent lookup finds.
- OpenTTD's others: an explicit specialization in `<codecvt.h>` about 52, `base_station_base.h` 40,
  `pool_func.hpp` 27, and about 60 that name a file by another path.  LLVM's: `Formula.h` 12,
  `DataLayoutInterfaces.h` 9, `found-since` 9, and causes of seven files or fewer.
- The server looks at every file it read, about 1,300 of Skia's, after each request, once for all
  that wait.  Less often would let a header pass that was written meanwhile.
- An explicit instantiation definition in a shared file is emitted by every unit, so each file
  that does not include it is a miss.  Exact, and rare.
- 41 files of `dm` are `found-since`, not traced.  A file with a
  function, included in `extern "C"` by one and outside by another, is a miss also when each
  function says its linkage itself.
- The order of messages with a stop differs from the plain compile's for the parser's warnings;
  vbuild does not see it, as a compile that prints is a miss.
- `share_from` and the snapshots of `stable-array.h` are left of the first design (#2061).
- Windows has no fork and shares nothing.
