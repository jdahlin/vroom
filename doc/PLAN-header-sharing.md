# Header sharing in vbuild

Status (2026-12-27): built (HS0-HS5).  Not run in CI yet; open points at the end.  Why it is
made this way and not another is [RESEARCH-header-sharing.md](RESEARCH-header-sharing.md); the
design before it, deleted, is [PLAN-cxx-prefix.md](PLAN-cxx-prefix.md).

vbuild analyses the headers that a group of compiles have in common once, and forks a process
per file from there.  A cold Skia build (551 files) takes a quarter of the instructions.

## Rules

1. **The result is the command's own.**  The object, the depfile and what is printed are byte
   for byte those of the command run alone.  A compile that can not show it is a *miss*: what it
   wrote is removed and the command runs alone.  A miss costs time and never changes a result.
2. **Nothing in the build changes.**  No header list, no project name, no option of the
   compiler.  `vbuild_prefix = none` in a manifest leaves its compiles alone;
   `vbuild_prefix = FILE` names the file to share.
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
   sources reach them.  Left out: a header that few sources reach, one that is reached by
   several paths, one that does not compile there.
3. `boundary-server.cpp` runs the group's command with that file as `-include`.  The front end
   analyses it and calls back before it opens the main file
   (`driver::Environment::cxx_boundary`).  The server then reads jobs from a socket and forks for
   each; the child takes the job's names and `-D` differences and goes on with the compile.
4. In the child `unit-watch.cpp` holds what the front end tells against the rules below.  The
   first that does not hold ends the child.

The server ends when a file it read or looked for changed (device, inode, size, time; a
directory's time for one that was not there), when it has a thread, when the headers use
`__DATE__`, `__TIME__`, `__TIMESTAMP__`, `__BASE_FILE__` or `__COUNTER__`, and when they leave a
`#pragma` in effect.  C and C++ commands have no server in common; C is compiled as before.

`-d report=FILE` says for each compile `shared`, `missed` (with the reason and the file),
`failed` or `no-server`.

## What makes a compile a miss

The interface is `PrefixWatch` in `include/frontend/cplusplus/prefix-fact.h`.  A file is
*reached* when the unit includes it, itself or through a reached file.

| Reason in the report | The unit |
|---|---|
| `macro` | reads a macro as another than it was when the shared file was read, or uses the guard of a file it has not reached |
| `included-after-macros` | defined a macro whose name is in the text of a header it includes later |
| `included-nested` | includes a shared file inside braces, `extern "C"`, or a `#pragma pack` or visibility |
| `depends-on` | uses a declaration, definition or default argument of a file not reached by then, or finds a function that an unreached file's hides |
| `altered` | uses an entity that an unreached file gave an attribute, `inline`, an explicit instantiation or a specialization |
| `found-since` | declares a function that a lookup made for the headers would have found |
| `printed` | prints anything |
| `failed` | does not compile in the child |

**Macros are the unit's own.**  The preprocessor records what each shared file read, defined
and included, in order.  At the boundary the macros go back to what they were before; when the
unit reaches a file, its record is replayed and each read compared
(`frontend/pp/translation-unit.cpp`).  The depfile's entries come out in the unit's order.  Of
an `#ifndef X`, `typedef`, `#define X` that several files have, each file's is run
(`PrefixDeclaredOnce`), so whichever the unit reaches declares it.

**What an answer leans on.**  The headers' own analysis is checked too: for each file the unit
reaches, what its declarations asked must hold with what the unit has reached by then.  So must
what is behind an answer that the analysis keeps (an instantiation, a satisfied constraint), at
each use of it.  What is asked only to judge a candidate function counts if the unit has the
candidate.

**Early lookups.**  The headers' templates are defined at the boundary and not at the end of the
unit ([temp.point]/7), where the unit's own declarations would be seen.  Each lookup made then is
kept, with its operands, and asked again at the end.

**Hiding.**  A function of an unreached file may end a lookup before it gets to one that the
unit alone would find.  Only what the operands may call counts: by the number of parameters, an
enumeration's own type, and a parameter `X<T>` that takes only an `X` or a class derived from one
([temp.deduct.call]/4).

**Order.**  Emission, dynamic initialization and the numbers of lambdas and of unnamed entities
follow the unit's order of declarations and not the shared file's (`unit_order`, `precedes`).

## Tests

- `vtest vbuild-boundary`: 20 builds of `src/test/vbuild/boundary` and `cxx/run`.  Each compile
  is run alone and by vbuild; object, depfile and output must be equal, and each file states what
  it is to be (`shared`, `missed`, ...).  Nearly every rule above has a file that is a miss and
  one beside it that is not.
- `vtest cxx-boundary`: the stop itself, without vbuild.
- By hand, after a change of a rule: the three projects below, every object and depfile compared.

## Numbers

2026-12-27, x86-64, six cores, libc++, `-O3`, `-j 6`, a cold build, `instructions:u`.  The
machine was loaded, so instructions first.  Every object and depfile is equal.

| | Plain | Shared | Files that shared |
|---|---:|---:|---:|
| Skia, `libskia` | 1,164 G | **299 G** | 504 of 551 (91 %) |
| Skia, `dm` | not measured on this main | 1,780 G | 1,540 of 1,787 (86 %) |
| Stockfish 17.1 | 82.4 G | **49.5 G** | 21 of 23 |

A compile that shares nothing, against main: the front end +0.33 % on ten standard headers
(1,793.8 to 1,799.7 M), none on an empty file (budget: +0.5 %).

Wall time of a cold Skia on the loaded machine (load 8 to 9): 6.2, 6.3 and 6.5 s shared, 18.8 s
plain (one run).  Clang 23 under ninja took 38.7 s earlier the same day, so this is about six
times clang; the goal of ten (3.9 s) is not reached.

The last round of checks (a review that looked for wrong results) costs Skia 5 %: 516 files
shared before it, one of them with a wrong object.

Skia's 47 others: `SkSwizzlePriv.h` altered by another file 6, compiled alone from the start 5,
`SK_CPU_X64_LEVEL` 4, and causes of three files or fewer.

Measured and not built, so that it is not tried again: lexed tokens in shared memory (at most
2 %); compiled functions kept between files (0.47 of 4.6 MB of code); 2 MB pages; one group for
all commands that differ in `-D` (`SKIA_IMPLEMENTATION` is read by every file); every header a
source has instead of those that ten have (495 shared for 513).

## Where the code is

| | |
|---|---|
| `src/bin/vbuild/` | the server and the jobs, the choice, the rules; about 2,500 lines |
| `src/frontend/pp/translation-unit.cpp` | the record and replay of macros and includes, 900 |
| `src/frontend/cplusplus/`, `src/driver/` | the stop, and the calls that tell a fact, 2,100 |

The front end's part is larger than was wanted.  What is in it has to be: the replay needs the
preprocessor's tables, and only the analysis knows what it looked up.

## Open

- **Choosing is on by default** for every group of two files or more.  Whether it stays so is
  the owner's decision.
- Not covered: two files with the same declare-once group, one of them inside a namespace; a
  using-declaration that brings in a function whose address is taken and which is not called.
- An explicit instantiation definition in a shared file is emitted by every unit, so each file
  that does not include it is a miss.  Exact, and rare.
- 41 files of `dm` are `found-since`, not traced.  A file included in `extern "C"` is a miss also
  when that changes nothing.
- The order of messages with a stop differs from the plain compile's for the parser's warnings;
  vbuild does not see it, as a compile that prints is a miss.
- `share_from` and the snapshots of `stable-array.h` are left of the first design (TODO.md,
  R24-168).
- Windows has no fork and shares nothing.
