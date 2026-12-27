# Header sharing on sema2 (steps HS0-HS6)

Status (2026-12-27): HS0-HS5 are built, HS6 is not started.  Why these steps and
not others is [RESEARCH-header-sharing.md](RESEARCH-header-sharing.md); what the feature was
before it was deleted is [PLAN-cxx-prefix.md](PLAN-cxx-prefix.md).  Update a step's status here.

Goal: the headers that the files of a build share are analysed once per build.  Reference
point: cold Skia `libskia.a` in 6.1-6.5 s on six cores, which the first analysis reached on
2026-12-21 and main lost on 2026-12-25.

## Rules of this plan

Simplicity first, then speed, each held by a test:

1. **One meaning.**  A file that takes a prefix P is compiled as `-include P x.cpp`, which
   clang defines.  There is no option for it and nothing else is defined.
2. **One mechanism at a time.**  The first one is the one that needs no change to the
   analysis' storage: a process that has analysed the prefix forks a child per file.  A
   second mechanism (threads over sealed tables) is built only if HS6's numbers ask for it.
3. **No list of state.**  Nothing in this plan enumerates the members of `Storage`, `Context`
   or the parser.  A step that would need such a list is the wrong step.
4. **Outside the analysis.**  `sema2/` learns no word of this: no prefix, no hidden file, no
   sharing.  The front end offers a small interface (below) and vbuild holds the mechanism
   and every policy.  Decided by the owner, 2026-12-26.
5. **No option that tunes.**  No environment variables, no levels.  A file takes the prefix
   or is compiled alone, and vbuild says which and why.
6. **A fallback is a compile without the prefix**, never another meaning.
7. **Every step has an identity test and a number**, and a compile without a prefix costs no
   more than today: the front end's instruction gate, +0.5 %.
8. **Not built unless measured to pay:** early instantiation at the boundary, lowering that
   skips the prefix, a prefix of project headers, an image on disk.

## HS0. What a file costs today.  Status: measured (2026-12-26).

`v++ -std=c++20` built from `3df0b1b60e` (ten commits before `18640d949a`, lowering
unchanged since), libstdc++, x86-64, `perf stat -e instructions:u`, pinned; load 15, so
instructions only.

| File | `-fsyntax-only` | `-c -O0` | `-c -O2` |
|---|---:|---:|---:|
| `int main(){}` | 3.5 M | | 4.3 M |
| `<vector>`, empty `main` | 596.3 M | 597.4 M | 596.8 M |
| ten headers (`<vector>` ... `<variant>`, `<iostream>`), empty `main` | 2,117.2 M | 2,122.7 M | 2,122.3 M |
| `<vector>`, `<string>`, `<map>`, a `main` that uses them | 1,101.7 M | 1,160.5 M | 1,238.0 M |

- **Lowering, code and the object of a file that uses nothing are 0.26 % of it** (5.6 M of
  2,122 M); `Lowering::scope`, the walk over every declaration, is 0.01 % of the profile.
  The first analysis spent 49 G of 82.9 G on Skia lowering the prefix's inline functions;
  sema2 emits those where they are used and does not have the problem.  So "lowering by
  use", the research's first step, is not a step: there is nothing to win before a prefix
  exists, and HS2 checks it again after.
- **The headers are all of it**: 2,117 M against 3.5 M.  The profile is flat (the lexer
  3.9 %, then token conversion, name lookup, the preprocessor at about 1 % each): no single
  function to fix instead of sharing.
- **A file's own use is the next cost**: +5 % for code at `-O0`, +12 % at `-O2`, on top of
  the instantiations in the 1,102 M.  Sharing does not touch it.

The number to beat, per file, is therefore the whole front end on its headers, and the floor
is about 5 M instructions plus what the file itself uses.

## Where the code is

| | In the front end (`frontend/pp`, `frontend/cplusplus`) | In vbuild |
|---|---|---|
| The stop | a callback when the files of `-include` are analysed and the main file is not yet entered (I1) | what happens there: a fork, and the job's new names |
| The prefix | nothing: it is `-include P` | which headers, per group of compiles; making P; dropping a header that does not fit |
| Staleness | the files a compile read and asked for (I3) | the key of a group, the check before each fork, ending a server |
| The include check | the files a unit's code depended on (I2) and the files its includes named (I3) | the comparison, the verdict, the compile again without a prefix |
| Reports | | which files took the prefix, which did not and why, times |

So the front end has no `-fcxx-prefix=` option, no hidden declarations and no "not
transparent" error.  It compiles `-include P x.cpp` as always and answers three questions.

## The interface

All of it is in `include/frontend/cplusplus/compile.h` and `include/frontend/pp/pp.h`, set
through the driver's `Environment`; a compile that sets none of it runs today's code.

- **I1. Boundary.**  `boundary(job)`: called once, when every declaration of the
  command line's `-include` files is analysed, the analysis is at rest and the main file has
  not been opened.  The callee may give the job another main file, output, depfile and
  debug name before it returns.  It is called in the process and on the thread of the
  compile, so a fork inside it continues the compile in the child.
- **I2. Depended-on files.**  `depends_on(file)`: called, once per file, for a file whose
  declaration the analysis chose (a name found, the function or specialization a call or
  an id selected, the definition that made a class complete) or whose macro the
  preprocessor expanded or tested, from the boundary on.  It reports; it decides nothing.
  In `sema2/` this is one function on `Context` that takes a declaration, called where
  those four choices are made, and a bit per file so that the second call is a test.
- **I3. Files.**  What the preprocessor already keeps for `-MD`, as a query: the files read
  or skipped by a guard, in order, with who included each (`dependency_note`,
  `location_included_from`), and the count at the boundary; new, the paths asked for and
  not found.

I2 is not specific to prefixes: it is "what did this compile read", which a check for
unused includes, vref and a later cache per header need as well, and which the research
found missing (its section 6, row 10).

What the interface rules out: anything that needs the analysis' tables shared between
compiles in one address space.  Outside the analysis there is the process boundary and
nothing finer, so the mechanism is a fork, and a host without one (Windows) shares nothing
until that is decided again (HS6).

## HS1. The boundary (I1).  Status: done (2026-12-27).

As built: `driver::Environment::cxx_boundary` (`include/driver/driver.h`), which the job hands
to the front end as `CplusplusCompileOptions::boundary`; `leading_part` in
`frontend/cplusplus/driver/compile.cpp` (the first half of the parse, the analysis of its
declarations, the callback, `pp::main_enter`, `TokenStream::resume`);
`Analysis::leading_declarations` and `translation_unit` in `sema2/sema2.h`.  The suite is
`vtest cxx-boundary` (`bin/vtest/suite-cxx-boundary.cpp`): 233 tests of `cxx/run`, each
compiled plain, stopped, and renamed from an empty main file; exit status, diagnostics,
object and depfile equal, with and without `-g`, at `-O0` and `-O2`, also under
`VCC_SYNTAX_RELEASE_CHECK=1`.  By hand once, the same comparison on `<vector>`, on ten
libstdc++ headers and on three used ones: equal.

Instructions of a compile without a boundary, before and after (`-O2 -c`, libstdc++):
empty file 4,094,507 and 4,094,832; `<vector>` 478.27 M and 478.27 M; three headers used
1,088.71 M and 1,088.79 M (+0.008 %); ten headers 1,758.1 M and 1,755.0 M.  Objects equal.

What differs from the text below, and what the suite found:

- One path in the analysis, two in the driver.  Without a callback the preprocessor is
  opened with its main file as before, and `translation_unit` analyses everything; the
  driver's `if (o->boundary)` is the one branch.  Opening every compile without its main
  file would change the plain compile for nothing.
- The leading part's syntax stays (`SyntaxRelease::Kept`): the analysis keeps no copies of
  what it reads again while the tree still grows, and a waiting body read syntax that had
  been given back.  In a forked child those pages are the parent's anyway.
- The lowering names the unit's initializer after the main file: it takes the name the
  callback gave.
- After an error in the leading part's parse nothing is analysed before the callback, and
  the unit's analysis does all of it, so the diagnostics are those of the plain compile.
  The leading analysis's own errors are not syntax errors for the rest.
- One difference is left, in the order of messages only: the parser's warnings in the main
  file come after the analysis's messages for the `-include` files, where a plain compile
  prints all of the parser's first.  The suite compiles with `-w` and does not see it.
- Not stopped: `-E`, `-S`, `-fcxx-dump=`, a precompiled header's build (their output is
  open before the compile).  A main file that is a module unit is one only when the
  leading part declares nothing.
- Found on the way, not the boundary's: `-g` crashed on an `_Atomic` vector type; the debug
  information describes it as the vector.

The step as planned:

The analysis is already a loop over top-level declarations
(`sema2/rules/basic/translation-unit.cpp`), the parser still has its two halves
(`Parser::prefix_declarations`, then `translation_unit` with `unit_begun`) and the
preprocessor `pp::main_enter`.  What is missing is the driver between them
(`frontend/cplusplus/driver/compile.cpp`) and two calls on `Analysis` in place of
`translation_unit()`: the declarations so far, and the end.  A compile without a callback is
the same two calls, so there is one path.

*Identity:* with a callback that does nothing, and with one that only renames the main
file, objects byte for byte those of today's `-include P`, over `cxx-run` with each test's
own system includes as P; a registered vtest suite.  *Number:* instructions within 0.1 %.
*Risk:* a rule that reads past its declaration; the identity test finds it.

## HS2. What a file pays after the boundary.  Status: done (2026-12-27): 6.4 M on ten headers.

Instructions from the callback to exit for a file with an empty `main` on the ten-header
prefix; HS0's bound is 5.6 M.  Suspects: `end_of_translation_unit` (`define_used`,
`check_used`), the tables sized by the number of declarations, `Lowering::scope`, teardown
(a child exits without destroying what it inherited: `process_ends_after_job` exists).
*Number:* at most 10 M; a fix is kept only if it moves that number and keeps HS1's identity.

Measured as the difference of two `v++` processes under `perf stat -e instructions:u`, one
that exits in the callback and one that runs to its end (deterministic to about 50,000;
the thread counters of `port/performance-counters.h` were not, on a loaded machine).
`-std=c++20 -O2 -c`, libstdc++, P the file's own `#include` lines:

| File | To the stop | After the stop, as HS1 left it | With the fix |
|---|---:|---:|---:|
| `<vector>`, empty `main` | 464.6 M | | 2.0 M |
| ten headers, empty `main` | 1,658.2 M | 84.4 M | 62.4 M |
| three headers, a `main` that uses them | 789.1 M | | 279.3 M |

Where the 84.4 M of the ten-header file went: 56.5 M `TemplateRules::define_used`, 21.9 M
giving memory back before the analysis (`process_ends_after_job`: line tables, the lexer's
file contents, the parser's lookup), 5.0 M the lowering, 0.4 M opening the unit, 0.3 M code
and object, 0.1 M each for the main file's parse, lambda escapes and `check_used`, and 0.1 M
of teardown.  None of the other suspects is there: no table is sized by the number of
declarations at a cost that shows, and `Lowering::scope` is inside the 5.0 M.

- **Fixed:** memory made before the boundary is not given back after it (22 M; a forked
  process shares those pages, so nothing was won).  HS1's suite unchanged.
- **Fixed, with a check (D4, decided 2026-12-27):** `define_used` defines, at the end of the
  translation unit ([temp.point]/7), the specializations the headers themselves use.  They
  are now defined at the boundary (`Analysis::leading_declarations`), once for every file.
  That is not the same program in general: a call in a template that finds its function
  by argument-dependent lookup sees the main file's declarations at the end of the unit and
  not at the boundary.  `template <class T> int call(T t) { return f(t); }` used in P with
  `n::S`, and `namespace n { int f(S); }` in the main file, compiles with clang, gcc and
  the plain v++; the standard calls it ill-formed, no diagnostic required, and real code
  has it.  So the analysis keeps, for the definitions made at the boundary, each namespace
  argument-dependent lookup searched with the name it searched for
  (`Context::early_lookups`), and at the unit's end asks whether one of those names was
  declared in its namespace since.  If so, or if a definition at the boundary was
  ill-formed, the compile **missed**: `Environment::cxx_boundary_missed` is set, no output
  is written, and the caller compiles the file without a boundary.  A specialization whose
  template has no definition yet stays for the end, as before.

  | File | Plain | To the stop | After the stop |
  |---|---:|---:|---:|
  | `<vector>`, empty `main` | 478.8 M | 464.8 M | 1.9 M |
  | ten headers, empty `main` | 1,755.1 M | 1,714.6 M | **6.4 M** |
  | three headers, a `main` that uses them | 1,088.7 M | 843.0 M | 226.6 M |

  None of the three misses; objects equal to the plain compile's.  The suite has the cases
  (`cxx/run/boundary-adl-*.cpp`: a function found only at the end, a better overload at
  the end, and names that change nothing), which also run as programs in `cxx-run`; a test
  that misses says so in a comment, and a miss without it fails.
  What the check does not look at: a namespace made inline, or a using-directive, added by
  the main file to a namespace the headers' calls searched.  An explicit specialization in
  the main file of what the headers already use is an error with and without a boundary.

## HS3. vbuild forks at the boundary.  Status: done (2026-12-27), with a given P; see "Open" below.

`src/bin/vbuild/`: a server process per group, single-threaded, runs the group's first job
with I1 set; in the callback it reads the next job, forks, and the child renames the job
and returns into the compile.  vbuild itself is threaded and never holds a prefix, so it
never forks one (the deadlock of 2026-12-21).

- The key of a group: the command line less the file's own names, the directory, the
  environment the driver reads, vbuild's own binary.
- Before each fork the server compares I3's files, read and not found, by device, inode,
  size and mtime; on a difference it ends and vbuild starts another.
- A prefix whose text expanded `__DATE__`, `__TIME__`, `__TIMESTAMP__` or `__BASE_FILE__`
  is not used (I2 reports the macro's use before the boundary too, to this end).
- A child that fails, for any reason, is compiled again alone; its diagnostics are that
  compile's.

*Identity:* objects byte for byte HS1's with the same P, at `-O0` and `-O2`, one child at a
time and six, also under ASan.  *Numbers:* Stockfish and Skia `src/core` with a given P:
instructions, CPU with system time apart, wall at `-j 6`, a child's private dirty memory.

**As built** (`src/bin/vbuild/boundary-server.cpp`, `build.cpp`; front end: `BoundaryFiles::read`,
`pp::names_time_or_main`, `driver::read_ahead_set`):

- A group is the wanted compiles whose argv is equal once the main file (an explicit input
  of the edge), `-o X`, `-MF X` and `-MT X` are taken out, with the same directory, and that
  have an `-include`.  A name given another way (`-MQ`, a response file, `-MD` without
  `-MF`) leaves the compile alone.
- A group's first dirty compile goes to a server only when another of the group is dirty and
  waiting: an edit of one file compiles as before.
- `vbuild --compile-server ARGV` is the group's first job run with I1 set, started by
  `posix_spawn`.  At the boundary it reads jobs from a socket (the four names, and by
  `SCM_RIGHTS` the pipes for the child's output and its record), writes `F` and forks; the
  child prints what the compile printed before the boundary, takes the names and returns
  into the compile, and at its end writes its status, whether it missed, CPU and peak RSS.
- vbuild takes the child's result when it succeeded and did not miss.  Otherwise it removes
  what the child wrote and runs the compile alone; `-d report=` says which
  (`shared`, `missed`, `failed`, `no-server`), and has a row per group for its servers.
- The server ends without a child when its compile has a thread at the boundary (the
  lexer's read-ahead is off in the server and on again in each child), missed for every
  main file (HS2's early error, or the date macros and `__BASE_FILE__`), or read a file
  written since it began (by the clock file times come from).  Before each fork it compares
  the files read (device, inode, size, mtime) and ends on a difference.  After a server
  that forked, the group's next job starts another; after one that did not, none.

**Tests:** `vtest vbuild-boundary` (needs the target `vbuild`): the tests of `cxx/run` in 14
groups by their `#include` lines at `-j 1` and `-j 6` (158 shared, 1 missed, 2 no-server),
and `src/test/vbuild/boundary`: warnings of the header and of a file, an error, a miss, a
header that names the date, a header the build writes again between compiles.  Objects,
depfiles and the lines printed equal each compile alone; each compile's way is the one its
test states.  Passes at `-O0` and `-O2`.  Not run under ASan.

**Numbers:** Stockfish 17.1, 23 files, libc++, `-O3`, `-j 6` on six cores; P is the 44
standard headers its files include; a manifest made by hand for the measurement.

| Build | Instructions | CPU | Wall |
|---|---:|---:|---:|
| no P (today) | 78.4 G | 12.0 s | 2.8 to 3.4 s |
| `-include P`, each alone | 89.6 G | 13.7 s | 3.5 to 3.9 s |
| `-include P`, shared | **39.6 G** | **6.2 s** (server 0.46 s) | **2.0 to 2.2 s** |

All 23 shared, none missed; 23 objects and depfiles byte for byte those of the compiles
alone.  A child's private dirty memory: mean 36 MB (22 to 191), of 69 MB resident; the server
86 MB.  System time was not taken apart.

Skia (`work/skia-src`, the 551 C++ compiles of `out/vcc`, libc++, `-O3`, `-j 6`); P is the 59
standard headers its sources include; manifests made from `ninja -t compdb` for the
measurement.  One group has 529 of the files, four more have 2 to 9, six files are alone.

| Build | Instructions | CPU | Wall |
|---|---:|---:|---:|
| no P (today) | 1,192 G | 186.6 s | 39 s |
| `-include P`, each alone | 2,428 G | 369.8 s | 88 to 98 s |
| `-include P`, shared | **475 G** | **74.6 s** (five servers 4.9 s) | **17 to 23 s** |

545 shared, none missed, none failed; 551 objects and depfiles byte for byte those of the
compiles alone.  The first run had six objects that differed: a copied constant was named
`.L__const.N` by the analysis' number of the object, which depends on whether a header's
specialization was defined at the boundary or at the unit's end.  It is now numbered by the
order in which code needs the copies (`cxx/run/boundary-constant-order.cpp`).  The objects
were not linked or run, and a child's memory was not measured here.

**Open:**

- **The miss check is by name** (D5).  With a P of only the 29 headers that three files or
  more include, 14 of the 23 files missed: each includes another standard header, which
  declares an `operator!=` in `std`, and a definition made at the boundary had looked
  `operator!=` up there.  None of those declarations could be called with the arguments in
  question.  Either P holds every header of a library the files use (HS5 then has to), or
  the check also asks whether the new declaration takes the call's arguments.
- The files a server asked for and did not find are not compared (I3, with HS4): a header
  that appears during the build earlier on the search path than the one P read.
- While a server analyses P, the jobs sent to it hold their `-j` slots.
- CI builds `vbuild` for the suite in the test's own command; that line has not run in CI.

## HS4. The include check, in vbuild (I2, I3).  Status: built and exact (2026-12-27); few files share yet, see "Open".

**The rule, and the reference it is held to.**  A prefix that vbuild *adds* is not in the
command (`vbuild_prefix = FILE`, a manifest variable of an edge or of the file; the command
has no `-include`).  The compile to agree with is therefore the command's own, with no
prefix: object, depfile and what it prints, byte for byte.  A child that cannot show it
agrees is a *miss*: it ends at once, what it wrote is removed, and the command runs alone,
without the prefix.  Nothing is skipped to get ahead: a header read once at the server is
never taken for a header the unit would read differently (the objection raised against
"each header is read once" compilers: `<assert.h>` after `NDEBUG`, a list expanded with the
includer's macro, a header compiled once per target; each is a test below).

**As built.**  The front end tells what happens and decides nothing
(`PrefixWatch` in `include/frontend/cplusplus/prefix-fact.h`,
`driver::Environment::cxx_prefix_watch`); what is kept of it, the rules and the verdict are
vbuild's (`bin/vbuild/unit-watch.cpp`, since HS5's project headers; "Depends" below are
the calls `uses`, `uses_text` and `uses_defined`):

| Fact | From | vbuild's verdict |
|---|---|---|
| `Reached` FILE at token N | the preprocessor: the unit's own includes name a prefix file, or a reached file includes it | kept: the set of reached files |
| `Depends` FILE at token N | sema2: a lookup of the unit's code found a declaration of FILE, an expression names one, the unit redeclares one; the lowering emits a function, object or vtable of FILE | miss unless FILE is reached before N |
| `DependsOrNext` FILE at N | sema2: the entity is declared by several files of the prefix (`va_list`: glibc's `<wchar.h>` and `<stdarg.h>`); one fact per file, the last a `Depends` | held if any of them is reached before N |
| `ReachedAfterMacros` | the preprocessor: the unit had defined a macro before it named the file | miss |
| `ReachedNested` | the driver: the include is inside braces, or under another `#pragma pack` or visibility | miss |
| `MacroUsed` | the preprocessor: the unit read a hidden file's include guard; or a reached file read a macro that is not, for the unit there, what it was when the file was read (below) | miss |
| anything printed | vbuild | miss (a compile alone prints the includes that lead to a warning) |
| `__COUNTER__` used by the prefix; `-g` | the driver; vbuild's key | no sharing |

**The macros are the unit's own, replayed.**  While the files of the prefix are read, the
preprocessor keeps, per *record* (one inclusion of a file that was read): the files it
included, in order; each macro it defined or undefined; each macro it read, as what
(the definition, or not defined); the last two with how many of its `#include` lines it
had run by then.  At the boundary the macros go back to what they were before the first
record (an include guard stays, hidden, so that the file is not read again).  When the
unit reaches a file, its record is replayed: its reads are held against the unit's macros
where they were made, its definitions applied, its includes replayed in between, in
order.  So `#ifdef` of an unreached header's macro is false, a macro defined twice has the
definition of the file the unit reached, and the depfile's entries are in the unit's
order.  A read that does not hold is `MacroUsed`: the unit, reading the file itself, would
have taken another branch.

A file read more than once has a record per inclusion (clang's `<stddef.h>`, libc++'s
wrappers of it, `<assert.h>`).  Where the unit reaches such a file, the record replayed is
the one whose reads fit the unit there, not the one the prefix happened to be at: a unit
that reaches only the prefix's *second* `<stddef.h>` gets what the first did, with
`__stddef_null.h` in its depfile where its own read has it (test `added-second-only`).  An
unguarded header that the unit includes itself is read again by the unit.  vbuild's report
(`-d report=`) has a `why` column with the fact and file of each miss.

**Deviations from the plan above.**
- Reach and order come from the preprocessor, not from a textual scan in vbuild
  (`scan.cpp` of `289b103f21` was not brought back): a scan cannot know which branch of a
  conditional an include is in.
- A miss ends the child when it is known, not when the child ends.
- **Most of the lines are in the front end, not in vbuild** (of about 1,050 added: the
  preprocessor 600, the C++ driver and sema2 230, vbuild 200).  The front end's part is
  facts only, but it is larger than "an interface".  Decision D6.

**Two differences found in the lowering, fixed** (they made any `-include` object differ
from the compile without it): an inline explicit specialization was emitted unused
([temp.expl.spec]/14, [dcl.inline]/6), and whether an unused inline variable is constant
was what the unit happened to have evaluated.  Test: `added-b.h` of the suite.

**Identity.**  `vtest vbuild-boundary`, builds `added` and `emitted`
(`src/test/vbuild/boundary/added-*.cpp`, `emitted-*.cpp`): each unit's object and depfile
equal the command's alone, its report row is the one the test states.  Shared: a unit that
uses what it includes; includes after a declaration of its own; `#ifdef` of an unreached
header's macro; an assert-style header read again after the unit changes its macro.  Missed:
a macro defined before an include; an include inside a namespace; a list header expanded
with the unit's macro; a header compiled for two targets; a unit that prints a warning; a
prefix part that makes every includer emit an object, for the unit that does not include
it.  Shared, with the depfile in the unit's order: a unit that reaches only the second
inclusion of a file whose first inclusion includes more.  Failed alike: a name of an
unreached header, and a name used before its include.
The lowering fixes fail the suite when reverted.  `cxx-run` -O0 and -O2 4404, `cxx-boundary`
239, `vtest --check all` clean.

**Numbers** (instructions, user mode, `-j 6`; every object and depfile equal to the build
with no prefix in each row):

| Build | Instructions | Shared | Missed | Failed, then alone |
|---|---|---|---|---|
| Stockfish, no prefix, before HS4 / after | 75.10 G / 75.39 G (+0.4 %, no observer) | | | |
| Stockfish, `-include P` shared (HS3), before / after | 35.80 G / 35.81 G (observer set) | 23 | 0 | 0 |
| Stockfish, P added by vbuild | 66.3 G | 7 | 16 | 0 |
| Skia, no prefix | 1,190 G | | | |
| Skia, P added by vbuild | **826 G** | 309 | 217 | 19 |

**Open.**
- **Depfile order: closed** (D7, decided 2026-12-27: the child has the entries in the
  unit's order).  No file misses on it any more; what misses now is two real differences
  between the prefix's read of a header and the unit's:
- **A declaration made once, by whichever header comes first: closed 2026-12-27.**  Three
  causes, each traced before it was changed:
  - `#ifndef __pid_t_defined` / `typedef __pid_t pid_t;` / `#define __pid_t_defined` in
    several files.  While the prefix is read, each file's group is run
    (`pp::PrefixDeclaredOnce`), as if that file came first: a typedef declared again is the
    same one, and `DependsOrNext` holds with any of the files.  Only for a group of
    typedefs of plain names and one empty `#define` of the `#ifndef`'s macro, with the
    same tokens in each file; a macro the unit or another kind of text defines misses
    (`added-id-suppressed`).
  - libc++'s `<wchar.h>`: `#if !defined(X)` around nothing but `#define X`.  Its value
    decides only whether X gets the definition it has (`defines_only`).
  - `operator new` and `operator delete`, which every unit declares implicitly
    ([basic.stc.dynamic]/2), were a dependence on libc++'s `<__new/global_new_delete.h>`;
    hidden behind the previous cause.
  Not checked: two files with the same group, one of them inside a namespace.  The group
  then declares a second name that a unit reaching both in that order would not have.
- Closed 2026-12-27, both found by naming the declaration before writing code: the
  dependence on the *first* file that declares an entity (`va_list`; now any declaring file
  the unit has, `DependsOrNext`, test `added-second-only`), and the compiler's own lookups
  of `std::align_val_t` and `std::destroying_delete_t`, which classify allocation
  functions and are no dependence of the unit's.  Together 222 + 311 of Skia's misses.
- **A child that fails where the compile alone does not** (19 on Skia, all "redefinition
  of 'div'"): libc++'s `<stdlib.h>` has no guard the preprocessor knows (`#elif
  !defined(_LIBCPP_STDLIB_H)`), so a unit that includes it itself reads it again, over the
  declarations the prefix has.  The result is the compile's alone (it runs alone); the
  child's work is wasted.  Replaying its record there instead is exact only if the prefix
  included the file at file scope, which is not recorded.
- `ReachedAfterMacros` on `<functional>`, `<vector>`, `<bit>` (Skia, about 50): the unit
  defines a macro before the include.  Whether the header reads that macro is known now
  (the reads are recorded), so this fact can become a check of the reads; not done.
- Not covered, each accepts or changes nothing that was seen in the suites, and is listed
  so that it is not forgotten: an entity first declared in a reached file and *defined* in
  an unreached one (the dependence is on the first declaration's file); partial and
  explicit specializations, using-directives, default arguments and attributes that an
  unreached file adds; the order of two reached files against each other.  Until these are closed, D3
  stands: a prefix vbuild adds holds system headers only.
- A position is the unit's top-level declaration, so a whole namespace is one position.
- Not run: CI (ASan: below).

## HS5. vbuild chooses the prefix.  Status: built (2026-12-27); pays on Skia, not on Stockfish.

`src/bin/vbuild/choose-prefix.cpp`, and nothing in the front end.  A group of compiles
whose commands name no `-include` file and whose manifest names no `vbuild_prefix` gets a
file that vbuild writes (`.vbuild/prefix-HASH.h`); `vbuild_prefix = none` leaves a
manifest's compiles alone.

- **What goes in:** the library headers the group's sources include, by the names they
  include them by.  Which sources include one is read as text: the sources and the
  project's files they include (those under the directory the sources share), each file
  once, conditions not evaluated.  Text does not say whether a line is under a false
  condition (`<windows.h>`, `<immintrin.h>`), so a few compiles are asked: the ones that
  cover the candidates, four per header, with `-M`, or free from the last build's log.  A
  header goes in when most of those reach it and that share of the sources whose text has
  it is ten or more (half the group, of a smaller one).  System headers only, as planned;
  project headers are not measured.
- **In what order:** the order the sources reach them themselves (each header's mean place
  in its sources' dependencies).  This is what HS4's largest fallback needed: glibc
  declares `pid_t`, `va_list`, `ssize_t` in whichever header comes first, so the file's
  first declarer should be the one most compiles have first.  Alphabetical order shared
  110 of Skia's 545 compiles, this order 333.
- **When:** as the group's second dirty compile waits, not before: a build with nothing to
  compile reads no source, and one edited file compiles alone as before.
- The choice is about speed only; whether a compile takes the server's result is HS4's
  check, for each compile.
- Not done: dropping a header that does not fit (the plan's third bullet).  No header
  failed to compile in the file on either project.

Two changes to HS4's check came out of it, both in the preprocessor:

- `ReachedAfterMacros` was "the unit has defined any macro whose name was interned before
  the boundary", for every file reached afterwards.  With a smaller file the unit reads
  more library headers itself, which define such macros, and 15 of Stockfish's 23 missed
  on it.  Now: the reached file's own tokens have the name of a macro the unit defined or
  undefined, and the record has no read of it (a read is compared by the replay).
- A file the unit reads itself (no include guard) no longer counts as reached.  It did,
  which let a unit use what the file declared when the *prefix* read it, with other macros
  (`added-again-plain`: accepted before, an error alone).  The unit's own redeclarations
  are noted (`declared_again`), so only a redeclaration of what the prefix's reading
  declared is a dependence; `<assert.h>` after `NDEBUG` therefore misses.

*Identity, as measured:* objects and depfiles byte for byte against the build without a
file, Stockfish 23/23 and Skia 551/551 (stronger than the planned equal symbols and
sizes).  The programs were not linked and run.

| Cold build, `-j 6`, instructions:u | No file | Chosen, every source asked with `-M` | Chosen, by text and a sample |
|---|---|---|---|
| Stockfish, 23 compiles | 75.4 G | 72.4 G, 9 shared | **65.4 G**, 9 shared |
| Skia, 545 compiles | 1,190 G | 711 G, 469 shared | **527 G**, 468 shared |

The sample chose the same headers as asking every source, for Skia's largest group.  Taking
a header as soon as one asked compile reached it gave 912 G: `<immintrin.h>`, which many
sources name and few reach, made 172 compiles miss.  Stockfish with a file given by hand:
45.9 G, 18 shared.
Skia's wall time, three runs each on a loaded machine (load 7-14): 14.7, 14.8 and 21.3 s
against 27.1, 30.7 and 31.2 s without a file.  The plan's 6.5 s is not reached.

**Open.**
- Skia's remaining 76 misses: a macro name in a reached file's text (`<vector>` 18,
  `<stdlib.h>` 6, ...), `__STDDEF_H` 11, `__off64_t_defined` 6.  Stockfish's 14: the same
  text rule 6, `popcntintrin.h` 3, `__off64_t_defined` 3, `_WCHAR_H` 2.
- Whether choosing is the default for a small group (D8).

**Project headers (2026-12-27).**  The sources' own headers are chosen too, by the same
rule.  D3's reason to leave them out was the list of what HS4 did not cover; what a header of
the project's showed, each now checked and with a test (`ordered-*.cpp`, `chosen-*.cpp`):

- *Order.*  The lowering emits a namespace's members as they were declared, which is the
  file's order, not the unit's.  vbuild gives the unit's order (`unit_order`): by the first
  declaration that the unit has, a friend declaration being none, and an explicit
  specialization by the declaration that made it.
  Dynamic initialization follows the same order (`Context::precedes`, test `started`).
- *A class the unit only declares.*  Whether it is defined is asked in one place
  (`Declaration::is_defined`, and `Class::bases`), which tells; a unit that depends on it
  needs the file with the definition.
- *Paths.*  A file first reached by another path than the chosen file's misses: `__FILE__`
  and the depfile name it otherwise.  So a header that the sources reach by several paths
  (`"../types.h"`), or that includes one, is not chosen (`has_one_path`).  Included again by another path, it has both in the depfile.
- *A header that does not compile in the file* is left out: the server says which line,
  and the file is written again without it.

Objects and depfiles are byte for byte those of the build without a file: Stockfish 23/23,
Skia 551/551.  A compile without a watch is unchanged (three Skia files: the same objects,
instructions within 0.1 %).

| Cold build, `-j 6`, instructions:u | No file | Library headers | With project headers |
|---|---|---|---|
| Stockfish, 23 compiles | 75.4 G | **65.4 G**, 9 shared | 73.0 G, 5 shared |
| Skia, 545 compiles | 1,190 G | 527 G, 468 shared | **441 G**, 470 shared |

Stockfish's own headers all have several paths or include one that has, so none is chosen.
That it shared 5 and not 9 as before was not explained then (it shares 10 since the check below); its misses were `__need_wchar_t` 3,
`popcntintrin.h` 3, `__off64_t_defined` 2, `_WCHAR_H` 2 and a macro before an include 6.
With the rule for `defined` in an operand left out reverted, a file given by hand shared 13
and not 11, so that rule is where to look first (Skia needs it: 59 shared without).

**What an answer leans on (2026-12-27).**  Two gaps gave an object that was not the
compile's own, with nothing said; each was shown by a test first (`ordered-incomplete-*.cpp`,
`leaning-*.cpp`):

- *A header that leans on another it does not include.*  Its own analysis was not checked,
  only the unit's code.  Now vbuild keeps, per top-level declaration of the file it gives,
  what that declaration asked, and checks the files the unit reaches: each must have its
  answers from what the unit has reached by the end of that declaration.
- *An answer the analysis keeps* (an instantiated class, function or variable, whether a
  constraint is satisfied).  It is asked once, perhaps by a header the unit does not have,
  with a class defined that the unit only declares.  The front end says when such an answer
  begins, ends and is used again (`KeptAnswer`); vbuild keeps the questions behind it and
  checks them, and those behind them, at each use.

What is asked only to judge a candidate for a call counts only if the unit has the
candidate (`JudgedCandidate`): choosing it otherwise is a miss already.  What the
lowering asks of every class there is counts only inside an answer that the unit uses.

Redeclared templates are told of now, builtins are nobody's declaration.  Without the first a
template forward declared in one header and defined in another belonged to one of them only.
Stockfish shares more since; how much of it each of the two gives was not measured apart.

| Cold build, `-j 6`, instructions:u | Before | With the check |
|---|---|---|
| Stockfish, chosen, 23 compiles | 73.0 G, 5 shared | **65.0 G**, 10 shared |
| Stockfish, a file given by hand | 61.4 G, 11 shared | **52.5 G**, 16 shared |
| Skia, chosen, 551 compiles | 440.8 G, 470 shared | **437.7 G**, 474 shared |

Objects and depfiles are still those of the build without a file, all of them.  At first
Skia paid 12 % for the check (491.9 G, 458 shared), about half in each of two things:

- *Compiles that no longer shared.*  12 of the 14 missed on one line of a header, `*e` of a
  `unique_ptr<Expression>`: argument-dependent lookup asked for the bases of a class the
  unit only declares.  It is asked now when something is found through a base
  (`ArgumentDependentLookup::found_in`; tests `leaning-through-base`, `leaning-no-base`).
- *Finding the file of a token*, three times per question in each child.  The server finds
  the stretch of a file each token is in once (`PrefixText::section`); a child asks only
  when the unit reached it.

Page faults showed two more, now gone: a child that ended by `exit` freed the server's
tables, and what the server freed before the fork was where each child allocated, a page
copied for each.  Skia's CPU time is 44.6-44.9 s, 42.4-44.1 s before the check.

**Run, and a larger build (2026-12-27).**  Skia's test program `dm` (1,787 compiles, three
times the set above) gave three objects that were not the compile's own, from two causes
that the smaller set does not have; each has a test:

- *An unnamed namespace* defined again was not told of, so its members were placed by the
  first header that has one (`ordered-unnamed`).
- *The number of a lambda* (`$_0`) that a generic call names early: the walk over those
  stopped at one of a header the unit does not have (`ordered-lambdas`).  One such lambda in
  a header the unit has is numbered in an order that is not told: a miss
  (`ordered-lambda-in-file`; none in Skia).

| `dm`, `-j 6` | Instructions | CPU time | Shared |
|---|---|---|---|
| No file | 5,287 G | 515 s | |
| Chosen | **3,224 G** | 303 s | 1,004 of 1,787 |

Now 1,787/1,787 objects and depfiles are equal.  The programs linked from them behave the
same: `dm`'s 2,828 unit tests (one failure in both, and in clang's build: no emoji font),
891 drawn images identical; Stockfish's `bench` 2,030,154 nodes, the program itself byte
for byte.  ASan and UBSan report nothing: `vbuild-boundary`, `cxx-boundary`, Stockfish and
every eighth of `dm`'s compiles (223, 70 shared).  Two links of the same objects differed,
sharing or not: vlink ordered exported symbols by numbers its threads hand out (fixed,
`vlink-dyn`'s `exported-order`).  Not run: CI.

Not covered: two files with the same declare-once group, one inside a namespace.

**Towards ten times clang (2026-12-27).**  The owner's goal for a cold Skia (551 compiles,
six cores, `-j 6`).  Clang 23 under ninja takes 38.7 s, 228 CPU seconds and 1,923 G
instructions, so ten times is 3.9 s and 23 CPU seconds.  Not reached:

| Cold build, chosen file | Wall | CPU time | Instructions:u | Shared |
|---|---|---|---|---|
| Skia, before | 9.25 s | 43.4 s | 437.7 G | 474 of 551 |
| Skia, now | **5.8 s** (6.7 times) | **29.2 s** (7.8) | **299.5 G** (6.4) | 508 |
| Stockfish, 23 compiles | | | 65.0 G to 39.5 G | 10 to 21 |
| `dm`, 1,787 compiles | | | 3,224 G to 2,768 G | 1,004 to 1,162 |

Every object and depfile is that of the compile alone, in all three.  What was done, in
instructions of the Skia build where it was measured alone:

- *Fewer misses*: a lookup that finds nothing is no dependence (bases, conversion functions);
  unguarded files do what they do each time; an operator that takes only classes declared
  after the operands' types is never viable (`is_never_viable`).
- *vbuild chooses the headers in one round*, on all cores, and drops all lines in error at
  once.  Four compiles asked per header is right: three give 302 G, two 374 G (469 shared).
- *A process that ends after its job frees nothing*: page faults 5.5 M to 3.1 M.
- *VIR*: sweeps over every instruction read plain operand fields directly (336.1 G to
  317.3 G); only a function that another names is measured for inlining (311.8 G to 298.3 G).

One wrong object was found on the way, in `dm`: a function of a file the unit does not
include numbered the unit's lambdas (`ordered-lambdas-beyond`).  The fault was older; the
file had not shared before.

Tried and dropped: skipping the inliner's last round (nothing gained).  Keeping compiled
functions between files is not worth building: 0.47 MB of Skia's 4.6 MB of code is inline
functions and templates.

*What every child did again* (298.2 G to 285.9 G; Stockfish and the objects as before):
the section of each token is found once, in a table made before the children; an answer is
checked in the unit's order, so mostly once; and `unit_order` leaves out what the unit does
not have, almost half of the 11,000 declarations a child ordered.  Leaving it out is also
what a compile alone does: a unit is no longer missed for an object that a file it does not
include would emit (`emitted-without`).  `dm` caught a fault in the first version of the
table: the token before the unit's first is the added file's end until the unit's own takes
its place (`ordered-namespace-first`).

Built with ThinLTO (the `release` preset; all numbers here are of the plain build) the build
before this step took 6 % less time: 5.41 s for 5.77 s, 271.9 G for 298.2 G, equal objects.

What is left, for the 10 % to 20 % steps that remain:

- The first second: the headers are chosen (0.5 s) and then one process analyses them
  (0.4 s) while five cores wait.
- 43 files of Skia compile alone, about 2 G each.  Most differ for a reason: a macro the
  file defines, a header entered again, `error_code`'s converting constructor template.  Six
  are included inside `extern "C"` or `extern "C++"` and may be saved.
- In `dm`, 471 files miss because the unit declares what an early lookup would have found.
- The back end is the largest part of a child, spread over many passes.

### Commands that differ in their -D options (2026-12-27)

A compile whose command no other has joins the largest group whose commands differ from it in
`-D` options only (`find_groups`, `defines_from`).  The server runs the command of most of the
group; a child is given `#define` and `#undef` lines that make its macros the job's own, run
before the main file as if the file began with them (`driver::BoundaryFiles::definitions`).  What
a shared header read is then held against them as against a unit's own macros, so a header that
asks for one that differs is a miss.  `-U`, a name defined twice, function-like macros and names
with a leading underscore keep commands apart; so do `-I`, `-std` and `-march`.

Merging every such group was tried first and is worse: `SkAPI.h` asks for `SKIA_IMPLEMENTATION`,
so two files that shared a server of their own missed, and their sources changed the chosen file
for the other 529 (504 shared, not 508; 293 G instructions, not 286).  So a command of two compiles
or more keeps its server, and the file is chosen for the compiles of the server's command alone.

Skia 509 of 551 shared (508), 284.3 G (285.9 G); dm 1,180 of 1,787 (1,162), 2,687 G (2,730 G);
Stockfish the same.  Every object and depfile is the plain compile's.  Skia's other small groups
differ in an `-I` too and read `SKIA_IMPLEMENTATION`: nothing to gain there.

Found with it: a macro whose name a header makes with `##` was in no text and no read, so a unit
that defined it got the header's object as it was without it.  A pasted name is a read now
(`paste_tokens`; `defined-pasted-own.cpp`).

### The guard of a file not reached (2026-12-27)

The guard of a hidden file stays in the macro table, so that the unit does not read the file
again, and a unit that asked whether it was defined was a miss.  clang's `<stddef.h>` asks for
`__STDDEF_H`, the guard of its `__stddef_header_macro.h`, whenever a unit reads it itself.
`#ifdef` and `defined` now answer that it is not defined (`macro_is_defined`); a use of the name
as anything else is still a miss (`added-guard-*.cpp`).

Skia 513 of 551 shared (509), 280.6 G (284.3 G); dm 1,184 of 1,787 (1,180); Stockfish the same.
One `__STDDEF_H` miss is left in each of Skia and dm.  Skia's: `SkShaper_factory.cpp` includes
`<stddef.h>` a second time with the mark defined, and its group's file has a record of the first
time only.  That file is `<cstring>` alone, so a fix would save next to nothing.

### The kernel's time (2026-12-27)

By process, from `getrusage` and the user-mode page-fault event (no kernel profile here), a cold
Skia build before this step:

| | processes | system | page faults |
|---|---|---|---|
| children | 546 | 1.97 s | 1.86 M |
| compiled alone | 38 | 0.86 s | 0.80 M |
| servers, forks included | 6 | 0.54 s | 0.10 M |
| `-M` scans | 68 | 0.46 s | 0.38 M |

A child copied about 1,900 pages of the server's and touched 1,600 new ones.  Three causes were
the server's to remove (`boundary-server.cpp`):

- malloc in a child gave out pieces that the server had freed, each on a page of the server's:
  570 of the copies.  The server takes them from the lists before the first fork
  (`take_free_memory`).
- Each child made the C front end's tables of builtin and attribute names.  The server makes
  them (`cc::tables_ready`).
- Each child started threads to read ahead files that the server had read.  It starts none.

Page faults 3.17 M to 2.79 M (12 %).  System time, five builds each in turn on a loaded machine:
median 6.6 s to 5.3 s, least 5.4 s to 4.7 s.

What is left in a child is mostly the write of a slot in a large hash table: the declarations by
scope and name are 230 pages.  Tried and worse: 2 MB pages for the heap
(`glibc.malloc.hugetlb`).

### The scans in one process (2026-12-27)

The compiles that vbuild asks with `-M` before it chooses a file ran as a process each and lexed
the same headers 58 times.  They run on threads of one process now (`vbuild --compile-each`),
which has one token cache; it ends when they are done, and vbuild reads their depfiles as
before.  When a compile ends the process, each is asked by itself, one after another.

By themselves the 58 take 0.12 s of wall and 0.65 CPU-s, not 0.26 s and 1.35.  A cold Skia:
275.5 G instructions (280.3 G), the same files chosen and shared.  Wall time on a loaded machine
(load 12 to 19), builds in pairs: a prototype was faster in 11 of 13, this in 7 of 11, median
0.8 s of 12.  To be measured again on a quiet one.

What else was measured for it, user cycles of a cold Skia by phase:

| | lex | preprocess | parse | sema | lower, back end |
|---|---|---|---|---|---|
| all | 2.3 % | 8.4 % | 14.1 % | 33.2 % | 28.2 % |
| children | 0.3 % | 3.2 % | 3.6 % | 17.5 % | 24.9 % |
| 37 compiled alone | 0.7 % | 2.5 % | 9.2 % | 14.0 % | 3.3 % |

So tokens in memory that all processes share are worth 2 % at most, and are not built.  Tried as
prototypes and not built: lone commands started first (faster in 10 of 13, peak memory 590 MB
for 683), with last build's misses compiled alone at once (7 of 13, 488 MB).

### What the files that miss miss on (2026-12-27)

A trace that names the declaration and does not stop at a file's first miss:

| the only causes of a file | Skia, of 32 | dm, of 539 |
|---|---|---|
| found-since: a header of the unit's own adds an operator | 7 | 480 |
| depends-on a project's header | 6 | 16 |
| depends-on a library header | 2 | 10 |
| a macro (`SK_CPU_X64_LEVEL`, glibc's guards) | 8 | 15 |
| the rest, most included inside `extern "C"` or `"C++"` | 9 | 18 |

The 480 take 137 of dm's 216 CPU-s, 284 ms each; a file that shares takes 39 ms.  Their
operators can not be chosen: the added file compares a `duration` with a `duration`
(or a `strong_ordering` with 0, two `basic_string`s), and the unit's `<variant>`, `<ios>`,
`<chrono>` or `<system_error>` declares one for `monostate`, `variant<...>`, `fpos<...>`,
`weekday`, `error_code`.  `is_never_viable` does not see it, as it asks whether any operand of a
type there was before could convert, and a lookup does not keep the types it had
(`Context::EarlyLookup`).  With them the question is whether *these* convert.

Choosing the headers does not help: with library headers that three sources have (not ten)
Skia shares 511, with every one 495; the files then miss on `error_condition.h`, depends-on.

### An operator the unit adds is asked about with the operands (2026-12-27)

An early lookup keeps the types of an operator's operands, and a later operator is asked at the
end of the unit's analysis whether it may be viable for them, by the conversion rules themselves
(`ArgumentDependentLookup::early_ones_stale`, `ExpressionRules::may_convert`), in their order and
reversed.  It takes the place of `is_never_viable`.  An operand whose type alone does not say what it
converts to (0, a string literal, a set of functions) may be anything.

| | shared | instructions |
|---|---|---|
| Skia | 519 of 551 (513) | 259.8 G (275.6) |
| dm | 1,623 of 1,787 (1,184) | 1,505 G (~2,684) |
| Stockfish | 21 of 23 | 39.1 G |

Every object and depfile is the plain compile's.  41 files of dm still miss on found-since, not
traced.

## HS6. Clean up, and what is not decided.  Status: not started.

- The leftovers of the first design go (TODO.md, R24-168): `prefix_share`, `prefix_hide`
  and `prefix_track` in the preprocessor (their policy is vbuild's now), `share_from` in
  the lexer and parser, `OwnedObjects::copy_on_access`, `StableArray::share_base`.
  `pp::main_enter` stays: I1 uses it.
- Open for the owner, with HS3-HS5's numbers: hosts without a fork, and whether the forks'
  system time (9-10 s of 30 on Skia with the first analysis) is worth a mechanism inside
  the front end after all.  Nothing in HS1-HS5 depends on the answer.

## Order and size

In the front end: HS1 (the driver and two calls on `Analysis`) and I2 (one function and its
four call sites, one callback in the preprocessor).  Everything else is `src/bin/vbuild/`:
the server (about 200 lines at `289b103f21`), the check, and `prefix.cpp` and `scan.cpp`
(1,230 lines there) cut to what one mode needs.  Stop after HS3 if a child's cost is not
within twice HS2's bound plus the file's own work.

## Decisions for the owner

- **D1. Fork, and only fork, until HS6.**  It follows from rule 4.
- **D2. The check is after the fact** (HS4): simpler than hiding, at the price of compiling
  a file that falls back twice.
- **D3. System headers only until HS4 has run on three projects without a miss.**
- **D4. Where the headers' own template definitions are made** (HS2): decided 2026-12-27,
  at the boundary, with the check; a file that misses is compiled without a boundary.
- **D5. How fine the miss check is** (HS3): open.  By name and namespace today, which is safe
  and misses whenever a file includes a library header that P lacks.  Recommended: keep it,
  and have HS5 put every header of a library in P; refine only if real projects still miss.

- **D6. Where HS4's code is**: the owner's direction (2026-12-27) is as much as possible in
  vbuild.  The rules of the analysis' side are there now (`unit-watch.cpp`); the front end
  has the calls that tell and, in the preprocessor, the replay of macros.  Before: the facts need the preprocessor and sema2; the
  alternative that keeps the front end smaller is to drop the `Depends` hooks of sema2 and
  have vbuild miss whenever a unit does not include every file of P, which shares far less.
- **D7. Depfile order** (HS4): decided 2026-12-27, the child has the entries in the unit's
  order; done

**D8. Is choosing a file the default?**  Open.  It is on now for every group of two
compiles or more without a file of its own; `vbuild_prefix = none` turns it off for a
manifest.  It saves Stockfish 13 % and Skia 56 % of the instructions.  Options: on (as built); on from
some group size; off until the declare-once fallbacks are gone..