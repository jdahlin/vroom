# Header sharing on sema2 (steps HS0-HS6)

Status (2026-12-26): a proposal; HS0 is measured, nothing else is started.  Why these steps and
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

## HS4. The include check, in vbuild (I2, I3).  Status: not started.

When a child ends, vbuild has the files its code depended on (I2) and the files its own
includes named (I3, after the boundary), and from the server the prefix's include graph.  A
file is *reached* if the unit named it or a reached file includes it.  **A depended-on file
that is not reached means the object is thrown away and the file compiled alone.**

- Nothing is hidden and no compile fails for it: the check is a set difference after the
  fact.  A file that falls back is compiled twice; the first analysis had 24 of 496 on Skia.
- It covers what the earlier check listed as not checked: a lookup from an instantiation at
  the unit's end reports its file like any other.
- Not covered, listed: a hidden overload that is *not* chosen but makes a call ambiguous (a
  compile error, so a fallback anyway), and a default argument a redeclaration in an
  unreached file adds.
- Order (a macro the unit defines before an include that a prefix header tests) stays
  vbuild's textual scan of the unit, `scan.cpp` of `289b103f21`.

*Identity:* a case per row of PLAN-cxx-prefix.md's table of differences: the build's output
equals a build without a prefix.  *Numbers:* fallbacks on Stockfish, json and Skia; I2's
cost, under 0.5 % of a compile with no observer set and under 1 % with one.

## HS5. vbuild chooses the prefix.  Status: not started.

- A group's prefix is the headers at least ten of its files reach, **system headers
  first**: 87 % of Skia's included lines, no project context, nothing a header makes every
  file emit.  Project headers are a second measurement.
- Chosen in the build itself from `-M` of the sources, run as vcc jobs; no log of an
  earlier build and no "compiled alone once" gate, so a cold build shares.
- The whole prefix is tried first; a header that does not fit is the one the first error's
  include chain names, and is dropped.

*Identity:* `vbuild` and `ninja` build the same targets with equal defined symbols and
sizes per object, and the programs run (Stockfish's `bench` node count).
*Number:* cold Skia `libskia.a`, `-j 6`: at most 6.5 s.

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
