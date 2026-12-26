# Research: sharing header work between C++ translation units

Status (2026-12-26): research.  Nothing here is built on `sema2/`; every C++ mechanism below
went with vccd (2026-12-14) or with the first analysis (2026-12-25).  This collects what each
attempt measured and why it ended, what is left of them in the tree, and what the next attempt
should be.  It adds to [PLAN-cxx-prefix.md](PLAN-cxx-prefix.md) (the last design, as it was) and
[PLAN-pch.md](PLAN-pch.md); the deleted plans it quotes are named with the commit that has them.

Numbers are from the documents and commits named, taken on loaded machines at different dates:
compare within a row or a table, not between attempts.

## 1. Summary

1. **Headers are nearly all the work, and nearly all of it repeats.**  Skia: 99.7 % of a
   file's lines are headers, each distinct header line is compiled 156 times, the main files'
   own work is under 1 % of the front end.  The front end is 80-90 % of a cold build's CPU.
2. **Ten attempts, four mechanisms.**  Replaying a recording (tokens, parsed declarations,
   declarations of C), copying a snapshot (C's declaration cache, the memory image), the
   kernel's copy-on-write (fork from a process that has the headers), and reading frozen
   tables in place with the unit's changes beside them (threads).  Section 3 has each.
3. **What worked** is one analysed prefix per group of files: Skia's library in 6.1-6.5 s
   against 50 s for ninja with clang (2026-12-21, cold, six cores), LLVM with a PCH image at
   0.46 times clang's front-end CPU on its own PCH.  **What did not** is anything that checks
   or copies per declaration or per token: its cost follows the size of the headers, and
   it stopped at 1.3-2 times.
4. **Every design that won changed the meaning of the file** to `-include PREFIX`, and
   needed a check to get it back.  The check that was built (hide what the file did not
   include, refuse on a hidden use) cost 5-8 % of the files a fallback and left known holes.
5. **None of it was designed into the analysis.**  Each attempt found the first analysis'
   writes by trapping them (`mprotect`, soft-dirty bits) and patched tables one by one; a new
   member that was not added to the sharing list was a silent miscompile.  That is the
   reason to decide the next attempt now, while `sema2/`'s tables are still few.
6. **Recommended:** rebuild the shared prefix on sema2: the stop between prefix and file at
   a top-level declaration, a fork per file first, the include check from the start, system
   headers first; threads over a frozen base only if the fork's numbers ask for it.
   Per-header units that compose stay the end state and are not the next step.  Section 7;
   the steps are [PLAN-header-sharing.md](PLAN-header-sharing.md).

## 2. What there is to share

| Measure | Value | From |
|---|---|---|
| Skia `libskia.a`, 503 files: lines that are headers | 57.0 M of 57.2 M (99.7 %) | `RESEARCH-header-units.md` at `99405e1933` |
| ... distinct header lines | 366 k in 1,801 headers: each compiled 156 times | same |
| ... system headers' share of included lines | 87 % | same |
| ... headers that ten or more files include | 99.5 % of included lines | same |
| Skia `src/core`, 232 files: the main files' own work | under 1 % of 478 G instructions | `PLAN-header-units.md` at `d0c91cc52e` |
| ... by phase | preprocessing 35 %, parsing 38 %, analysis 25 %, code 2 % | same |
| Cold Skia, by `perf` | front end 81 % (analysis 38, parse 25, lexing and preprocessing 19), libc 10, VIR 3 | `PLAN-header-units.md` at `9fc5004b8c` |
| Stockfish, 23 files: headers' share of all work | 84 % | `d0c91cc52e` |
| What a file uses of what it includes (clang's lazy PCH loads, 210 Skia files) | 43 % of declarations, 40 % of types, 0.7 % of macros | same |
| Text two files share from their first token | Stockfish 0.4 %, V8 17.9 %, Skia 7-13 % | `PLAN-build.md`, `d0c91cc52e` |
| Text shared as whole headers with the same macro inputs | Stockfish 67 %, V8 54 % or more | `PLAN-build.md` |
| Function specializations made beyond the prefix, Skia | 48,528, of which 22,390 distinct | `9fc5004b8c` |
| Code emitted by more than one object, Skia | 0.2 MB of 9.2 MB | same |

Three consequences.  An exact prefix (two files agree from their first token) shares almost
nothing in C++, because each file includes its own header first; this is why C's declaration
cache does not carry over.  Sharing per header has a ceiling of 17-80 times on Skia, depending
on whether a header's variants count once.  And code generation is not where the repeated work
is: sharing emitted code would save 2 %.

Ceilings that were computed and still hold in shape: sharing headers alone cannot reach 20-30
times clang on a cold build, because what is left (the files' own text, their instantiations,
lowering and code) is above that budget; on Stockfish it is 15.4 G instructions against a
budget of 8.6 G (`PLAN-cxx-snapshot.md` at `8d82917fa0`, section 5).  Ten times was reached.

## 3. The attempts

| # | When | What | Mechanism | Best result | Ended |
|---|---|---|---|---|---|
| 1 | 2026-10/11 | C: header cache | a header's tokens recorded with what it read, replayed | exact; kernel `-E` at memory bandwidth | **in use**, serves C++ too |
| 2 | 2026-11 | C: declaration cache | snapshot of the parser's state after a file's leading headers, in a trie | 834 of 879 kernel files hit, 16 % of tokens skipped | **in use**, C only |
| 3 | 2026-11 | C: declaration replay | per header: what its parse read and made, validated and copied in | kernel -4 % instructions, 0 % time; PostgreSQL -14 %, -6 % time | off by default; decision open |
| 4 | before 2026-11 | First C++ front end: `cxx_fork_tus` | fork per file | nlohmann/json's 70 files 31.5 s to 12.4 s CPU | went with that front end |
| 5 | 2026-11-27 | `-fcxx-prefix=`, vccd's prefix workers | a worker analyses the prefix, forks per file | Stockfish 82.4 G to 33.1 G instructions, about 4 times clang's CPU | vccd removed 2026-12-14 |
| 6 | 2026-11-30 | Header units by replay | preprocessed units in a decision tree; parsed declarations replayed | preprocessing 3.0 times less (Stockfish); with parsing 1.76 times (Skia) | abandoned the same day for 7 |
| 7 | 2026-11-30 | Prelude and fork, `vbuild --prefix-server` | 5, with the headers ten files share chosen by vbuild | Skia `src/core` `-c`: 1.6-1.8 s against clang's 15.5 s | became 10 |
| 8 | 2026-11-30 | Shared image | threads reading a sealed base, own tails and overlays | ceiling computed: 1.6 times fork's CPU, 1.3 times its wall | stopped at the ceiling; ideas reused in 10 |
| 9 | 2026-12-06 | Precompiled headers | a recipe; vccd's worker keyed by it; a memory image | LLVM: image 88.7 s against recipe 228 s and clang's 210 s | worker went with vccd; the image never landed |
| 10 | 2026-12-17/21 | In-process shared prefix with an include check | threads over a frozen prefix; hidden files | Skia cold 6.1-6.5 s, 32 s CPU; clang 50 s, 295 s | deleted with the first analysis 2026-12-25 |

### 3.1 C: the header cache (in use)

`src/frontend/pp/header-cache-*.cpp`.  An `#include`'s tokens are recorded once per process
with the header's *read set*: the macros it tested or expanded with their values, the names it
tested while undefined, guards, `#pragma once`, `__COUNTER__`, `__INCLUDE_LEVEL__`, and how many
leading search directories its lookups depended on.  A later include with the same answers gets
the tokens; diagnostics, `#line`, `push_macro` and the time macros make a header uncacheable.
Published lock-free, never freed (8 GB cap).  Output is byte-identical to a run without it.

This is the one layer that is exact, has no fallback path that changes meaning, and survived
every clean-up.  The C++ front end reads the same preprocessor now, so C++ files compiled in
one process (`v++ --batch`, vbuild's threads) already share it (`cxx-token.cpp`:
`cxx_replayed`).  Its limit is the size of the win: preprocessing is 19-35 % of a C++ file.
It costs a lone compile a quarter to a third of its instructions on small files (TODO.md,
R24-57).

### 3.2 C: the declaration cache (in use) and declaration replay (off)

`src/frontend/c/declaration-cache.cpp` (769 lines) snapshots the C parser's whole state at the
declaration boundary after each of a file's leading top-level headers, in a trie keyed by
(header-cache entry, `__COUNTER__`).  It is exact because it demands an identical prefix.  The
C front end's state is 21 arrays and one heap with pointers stored as offsets, so a restore is
a page copy and one pass over locations.  Kernel files share long prefixes, so 834 of 879 hit,
yet only 16 % of tokens are skipped.

`src/frontend/c/replay.cpp` (4,105 lines, `VCC_DR=1`) goes further: per header-cache hit at
file scope it records what parsing the region read (older names, deep) and created, and in a
later file validates the entry against that file's bindings and copies the records in.  It is
Tromey's "hunks" with the dependency check he never built.  Measured 2026-11-13
(`MEASURE-replay.md` at `43a9c0ea3d^`): kernel -3 to -4 % instructions and no time,
PostgreSQL -14 % instructions and -5 to -6 % time, 514 MB of entries on a kernel build.  Its
cost is the lesson: every record is described a second time as a field schema, 17 hook sites,
and a review found about 30 fields missing from the schemas with the checker reading the same
schemas (`quality-cc-cache.md`, same commit).  Whether it stays is open (STATUS.md).

For C++ the two carry over only as ideas: the exact prefix is worth 0.4 % on Stockfish, and
per-declaration replay with a per-call check lost in attempt 6.

### 3.3 `-fcxx-prefix=` and vccd's workers (`PLAN-cxx-snapshot.md` at `8d82917fa0`)

Defined as: the file compiled as if `-include PREFIX` had been given, a meaning clang has, so
clang stayed the reference.  The plan compared six ways to give a file a private writable view
of about 130 MB of prefix state and chose fork, for the reason that decides every later
attempt: the first analysis was about 200 containers in eight objects, written in place
everywhere, and a fork needs no inventory of them.  Restore cost at 16 jobs: fork 8.5-27 ms,
private mapping in threads 22-55 ms, `memcpy` 54-65 ms.

What it took and found:
- A stop between the prefix's declarations and the file's, in all four phases; the front end
  parsed the whole file before analysing anything.
- Each child repeated the prefix's end-of-file work.  Draining the prefix's pending
  instantiations before the stop took 37.2 G to 33.1 G; it then broke a file that
  specializes a template the prefix had instantiated, so only system headers' templates
  were instantiated early.
- Lowering walked every declared name of the prefix in every child, and lowered every inline
  function of the prefix for the back end to drop: 49 G of 82.9 G on Skia until functions
  waited for a use.
- Objects cannot be byte-identical to a build without a prefix (order of labels and
  functions), for clang neither; "the same" became equal defined symbols and sizes.
- Project headers in the prefix: 13 of 23 Stockfish files gained symbols (an inline variable
  with a dynamic initializer in a header they do not include).
- "Lazier analysis of header bodies" was tried and not kept: 1.3 % of the prefix.

vccd ran a worker per key (the command line less the file's own names), validated every path
the prefix had asked about before each fork, and fell back on any failure.

### 3.4 Header units by replay (`PLAN-header-units.md` at `d0c91cc52e`)

The user chose real header units over the forced prefix: each header processed once and
composed into each file that includes it, keeping the file's own include structure.  Built in
one day:
- **Preprocessed units** (`-fcxx-header-units`): the header cache's idea in the then separate
  C++ preprocessor, with a decision tree per header over its inputs.  Exact (0 of 46 Stockfish
  and 0 of 551 Skia token dumps differ, TSan clean).  Preprocessing 18.9 G to 6.35 G on
  Stockfish.
- **Parsed chunks**: a header's top-level declaration recorded with a log of the parser's
  name-table calls, replayed when the log's answers match.  Exact, but 83 % of parsing was
  eligible and far less was replayed (scopes from outside the chunk, specialization regions).
  With both relocated, replays rose from 42.9 M to 72.3 M tokens and the run got *slower*
  (306.9 G against 199.7 G): 175 k replays answered otherwise and were parsed again.
- With six threads the registry's one mutex made the build slower until reads were lock-free.

The conclusion written then is the one to keep: *loading, not replaying*.  A replay still does
work in proportion to the header's size in every file (tokens remade with per-file identifier
numbers, logs re-run, nodes copied).  Ten times needs a per-file cost near a copy or nothing.
The designs proposed for that, and not built: build-wide identifiers so that arrays copy
without translation; an analysed header as an object file with relocations; one image of the
whole standard library per macro variant.

### 3.5 Prelude and fork in vbuild (`d0c91cc52e` section 5b, `PLAN-build.md`)

The simpler route measured the same day won: one prelude of the standard headers and the
project headers that at least ten files include, analysed once, a fork per file.  vbuild chose
the headers from the last build's dependency log, dropped the ones that do not compile
together, and admitted a file only after it had compiled alone once (`.vbuild-verified`), so a
first build shared nothing.  The size of the prelude mattered little around its optimum (ten
files: 1.62 s; two: 1.80 s; standard headers only: 2.82 s).

### 3.6 Shared image (`PLAN-shared-image.md` at `dddf809e4e`)

The first attempt at threads over a sealed base.  Its method is what to reuse:
- **A seal checker**: in a forked child every page of the parent made read-only, each first
  write recorded with its writer.  A child wrote 779 pages (3.1 MB) of a 294 MB parent, by
  kind: hash inserts (types, expression nodes, the instantiation index, identifiers), records
  written in place, appends into a base array's last page, lazy caches.
- **Frozen hash tables with a per-unit table** removed the largest kind for +0.85 %
  instructions.
- **Append-only arrays**: a private mapping per thread was no better than fork (5.8 ms a file,
  and mappings contend in one address space); an index compare in `operator[]` cost +4.2 % on
  every compile, +10 % in the prefix model.
- **The ceiling**: threads at best 1.6 times fork's CPU and 1.3 times its wall on six cores,
  because fork's cost was 2 s of system time in 4.8 s and the serial prefix bounds the wall.

### 3.7 Precompiled headers (PLAN-pch.md)

A vcc PCH is a recipe (the header's path, options that must match, inputs with size and
mtime), validated with clang's error texts, then run again.  Alone it saves nothing.  Keyed by
the recipe, vccd's prefix worker gave 3.7 times less CPU and 3 times less memory on 40
LLVMSupport files, and an empty file in a worker's child cost 0.16 G instructions and 49 ms
against 3.4 G from the recipe (clang on its own PCH: 0.125 G, 28 ms).  LLVM's 4,804 PCH users
need 15 worker keys when `-I`, `-W` and `-D` are deltas applied at the boundary.

The memory image (`-fpch-image`, never merged): the prefix's heap written as a fixed-address
file and mapped privately by the next process.  It needed its own heap under the front end,
`malloc` interposed into it, a non-PIE `v++` and a patch table for pointers into the binary.
LLVM: median file 0.647 s to 0.193 s (clang with its PCH 0.30-0.32 s); 610 objects identical
to the recipe's.  Images are 2.9 times clang's PCHs on disk (1,244 MB against 426 MB for five)
and the same size compressed: the same information, laid out for use, not for size.  It is
the only attempt that shares *between processes and builds*, which is what a build under
ninja or make needs.

### 3.8 In-process shared prefix with an include check (attempt 10)

`PLAN-header-units.md` at `9fc5004b8c`, merged as PR 1439 and after; the last form is
described in [PLAN-cxx-prefix.md](PLAN-cxx-prefix.md), the code is at `289b103f21`.

- **Threads over a frozen prefix.**  Objects identical to the fork server's on all 503 Skia
  files.  First slower than fork (7.0 s against 5.5 s) and twice its memory: the overlay test
  on every entity read, tables copied per unit, some 250 members of the analysis copied one
  by one.
- **What a unit needs of the prefix**, measured: 52 MB taken per file, 25 MB read, 7.7 MB of
  pages written, **0.17 MB of elements actually changed** and 0.6 MB appended.  The dirty
  pages were the bindings' hash table (916 MB over the build), record chains' ends (379 MB)
  and the type table (169 MB): scattered small writes.
- **What paid:** the unit's own hash tables searched first and the prefix's read in place;
  reads of shared entities through a const table (of 8.4 M records copied into overlays,
  5.4 M were never changed); scans over the whole entity table removed.
  **What did not:** a base-plus-tail index compare on the syntax tables (+0.85 % on every
  compile for tables that were never written).
- **Cold builds.**  The gate "compiled alone once" was what made a cold build share nothing.
  Without it and with the include check: cold Skia 6.7-7.0 s and 30 CPU-s against 18 s and
  105 CPU-s without a prefix.  Finding the header that does not fit from the first error's
  include chain, not by compiling each header alone, took making the prefix from 87 CPU-s to
  about what using it costs.
- **The include check** (`-fcxx-prefix-checked`): at the prefix's end every file it read is
  hidden; an `#include` in the unit shows that file and what it includes; a macro use or a
  lookup that finds only hidden declarations fails the compile and vbuild runs the file
  alone.  Also checked: the function a call chooses, explicit and partial specializations,
  a class completed by the file's own code.  36-38 of 496 Skia files fell back (24 after
  later fixes, 17 of them for a macro the prefix must not see).  Not checked: a default
  argument a hidden redeclaration adds, anything an instantiation or the unit's end looks
  up.  A hidden overload had been a silent wrong result until this existed.
- **Last numbers** (2026-12-21, cold, `-j 6`, loaded machine): 6.1-6.5 s wall and 32 s CPU;
  clang 50 s and 295 s; perfect use of six cores would be 5.3 s.  Left: the prefix's
  one-threaded analysis and the address space's lock shared by the threads.  Forked members
  tied with threads at load 6 and won at load 8-18, but a fork of the threaded process
  deadlocked.

## 4. What the attempts established

1. **The unit of cost must be the unit of sharing.**  Anything that validates or copies per
   token or per declaration scales with header size per file and tops out near 2 times
   (attempts 3 and 6).  A prefix validated once per file reached 8-10 times.
2. **A file changes very little of what it reads**: 0.17 MB changed of 52 MB taken.  The
   whole difficulty is that those writes are scattered: hash inserts, flags on records,
   chain ends, lazy caches written by `const` readers.
3. **Read the base in place; put a unit's writes elsewhere.**  Two-level hash tables (own
   first, base second) cost about 1 %.  Copy-on-write by the kernel is not cheaper in
   threads than fork.  An index compare on every array read is over budget (+4 to +10 %).
   So the base must be addressable without a compare: the same indices and the same
   addresses, with a unit's appends continuing in memory of its own.
4. **Reads must be const by type.**  `entity_table[e]` on a non-const table copied on reads;
   5.4 of 8.4 M overlay copies were never written.
5. **No list of members.**  `share_from` copied about 250 members one by one, C's snapshot
   restores "everything but 40 fields", replay has a schema per record.  Each list was wrong
   at the time it was reviewed.  State that is shared must be one struct shared as a whole.
6. **Seal and trap.**  `mprotect` on the base and a handler that names the writer found what
   audits did not; TSan alone misses a single-threaded write to frozen memory.
7. **Work that scales with the prefix hides everywhere after the front end**: lowering's
   walk over all declared names, vtable loops over all entities, teardown clearing 110 MB
   per child, a `getenv` per declaration.  A file with an empty main is the test: what it
   costs on a prefix is pure waste.
8. **Early instantiation must stop at the standard library** unless the unit's own
   specializations are checked.
9. **The forced prefix needs its check from the first day.**  Without it a missing
   `#include` compiles and a hidden overload is chosen silently.  A check that hides what
   was not included turns wrong results into fallbacks, and it is the same information a
   composed header unit needs.
10. **Byte identity is against the same prefix, not against no prefix.**  Sharing and not
    sharing one prefix must give identical objects; against the file's own includes, equal
    symbols and sizes and the program's behaviour.
11. **A serial prefix and one address space bound the wall time**; at high load processes
    beat threads.

## 5. What main has today (`18640d949a`)

In use:
- The header cache (3.1), shared by C and C++ files of one process.
- C's declaration cache; declaration replay behind `VCC_DR=1`.
- Precompiled headers as recipes: correct, no faster, and no suite runs `src/test/pch`
  (TODO.md, R24-32).
- vbuild compiles on threads of its own process (`bin/vbuild/build.cpp`), so there is one
  process to share in.  `v++ --batch` does the same for tests.

Left from attempt 10 with no caller (TODO.md, R24-168: "use it or delete it"):
- Preprocessor: `pp::main_enter` (a main file entered in a context that has read a prefix),
  `prefix_share` (a unit takes the prefix's macro pages, files and pragma state),
  `prefix_hide` and the hooks in `include.cpp` and `expand.cpp` that show a hidden file when
  the unit includes it (`frontend/pp/translation-unit.cpp`).  This is the include check's
  preprocessor half, complete.
- Lexer and parser: `TokenStream::freeze`/`share_from`/`resume`, `share_from` of
  `SyntaxTree`, `DeclaredNames`, `Parser`, `SourceFiles`, `DiagnosticConsumer`;
  `Parser::prefix_declarations`; `OwnedObjects::copy_on_access`.
- Storage: `StableArray::share_base` and `protect_read_only`, `port/page-snapshot.cpp`
  (a memfd and a private mapping, still used by `OwnedArray::clone_from` for 64 KB and more).

Gone: vccd; the stop between prefix and file in the analysis; overlays of entities; early
instantiation; lazy lowering of prefix functions; `vbuild --shared-prefix` with its choice of
headers (`prefix.cpp`, `scan.cpp`); the test suite (`suite-cxx-prefix.cpp` and
`src/test/cxx/prefix` at `289b103f21`).

## 6. sema2 and sharing

Read in the source at `18640d949a`; nothing was run.

**For it:**
- One owner.  `Analysis::State` holds a `Context`, which holds `Storage` by value
  (`sema2/storage/storage.h`): 35 `Table`s and 6 `List`s, records referring to each other
  by typed 32-bit `Index<Tag>`.  The first analysis had about 250 members in one class.
- No `const_cast` in the front end; one `thread_local` (`syntax_ambient`); two writable
  globals (`heap_calls`, `process_ends_after_job`).
- Bodies of templated functions already wait for their first use (`waiting_bodies`,
  PR 1724), and a waiting body sees namespaces as they were at its definition.  The first
  analysis measured lazier bodies at 1.3 % and dropped it; here it is the default.
- Syntax of a finished top-level declaration is already given back
  (`SyntaxRelease`), so the analysis does not depend on the whole tree staying.
- The process-wide identifier table exists (`port/intern.cpp`); only the C++ token's number
  is per file (`IdentifierTable`, first-seen order).

**Against it, in the order they would bite:**

| | What | Where | What sharing needs |
|---|---|---|---|
| 1 | No stop: the whole file is parsed, then analysed, then lowered | `driver/compile.cpp:304, 389, 400` | the cursor PLAN-sema2.md plans (`flush_through`), which names the header boundary as a use and is not written |
| 2 | `Table` is an `OwnedArray`: `realloc`, records move | `storage/table.h:146` | a base that stays where it is while a unit appends: reserved address space (`StableArray`), not a compare per read |
| 3 | Ten `unordered_map`s in `Storage` (`names`, `hidden_names`, `label_names`, ...) and more in `Context` | `storage/storage.h` | allocate, hold pointers, cannot be frozen or read in place: own-first, base-second tables (lesson 3) |
| 4 | Adding a name to an existing namespace writes old records: the previous member's `next`, the scope's `first`/`last`, the same-name chain's tail, a bloom word per scope | `context/context.cpp:701-824` | the largest writer of attempt 10 again (bindings 916 MB, chains 379 MB); scopes need a base part and a unit part |
| 5 | Flags and caches on records: `defined`, `used_undefined`, a class's `constructed`/`destroyed`/`calls`, a variable's cached constant with an `Evaluating` state, `satisfied`, `made`, `first_partial` | `model/function.h`, `rules/**/class.cpp`, `specializations.cpp` | a sparse per-unit overlay, written through an explicit edit (lesson 4) |
| 6 | Interning a type inserts | `storage/type-interner.h:43-55` | two levels, as 3 |
| 7 | `Handle` is a `const Storage *` and an index, and some `Context` arrays store handles | `model/handle.h:55-60` | harmless when the base is read in place, wrong for any copy of the state |
| 8 | `Context` holds dozens more persistent arrays and maps beside `Storage`, and the constant evaluator's memory | `context/context.h` | lesson 5: what is shared must be one struct; today it is two and a half |
| 9 | Lowering visits every member of every namespace and class, and sizes four tables by the number of declarations | `lower/lowering.cpp:157-235, 486-522`; `bit-field-units.cpp:247`; `debug-information.cpp:270, 295` | lesson 7; it is also a cost today, for every file, without a prefix |
| 10 | No record of what a declaration's analysis read.  `lookup-claims` is a dump made afterwards from expression records: no failed lookups, no scopes searched.  The parser's lookup log is filled only for dumps | `context/claims.cpp:307-327`; `parse.h:904-916` | nothing for a prefix with the include check; everything for composed header units |

Rows 2 to 6 are the same five kinds of write the seal checker listed for the first analysis.
The difference is that here they can be counted in one file.

## 7. Options

| | Option | Gain expected | Cost and risk | What it leaves |
|---|---|---|---|---|
| A | Nothing beyond the header cache | none; preprocessing is 19-35 % and already shared in one process | none | R24-168's leftovers to delete |
| B | Fork after a prefix (attempts 5, 7) | 8-10 times clang on Skia, proven | least code: the stop, the worker, the include check.  Linux only; a fork of a threaded vbuild deadlocked; 9-10 s of system time in 30 | no step toward sharing more than a prefix |
| C | Threads over a frozen base (attempt 10) on sema2 | the same, 1.3-1.6 times better at the ceiling, and portable | rows 1-9 of section 6; lost to fork above load 8 | the storage every later step needs |
| D | A trie of prefixes (HU5), on top of C | cold builds without a learning build; files that cannot take the common prefix take a shorter one | choosing the prefixes; memory per node | |
| E | Header units that compose (attempt 6's goal, HU6) | the file's own meaning, no forced prefix, 17-80 times ceiling | row 10, build-wide identifiers, merging what two units both declare; what clang's modules spend their bugs on | the end state |
| F | An image on disk (attempt 9) | the only one that helps `ninja` + `v++`, one process per file | a heap of our own, fixed addresses, a non-PIE binary; 3 times clang's PCH size | serves PCH users, not vbuild |

**Recommended: C, built so that B's check and D follow, in this order.**

1. **Lowering by use** (row 9).  *Measured afterwards and dropped* (PLAN-header-sharing.md,
   HS0): lowering, code and the object of a file that uses nothing of ten large headers are
   0.26 % of its instructions, the walk itself 0.01 %.  sema2 already emits inline functions
   where they are used, which was the first analysis' cost.  What is left of this step is
   one measurement after the stop exists (HS2).
2. **The stop** (row 1): `flush_through` at a top-level declaration, driven first by
   `-include`, so that "analysed up to here" is a state the driver can name.  Byte-identical
   objects with and without the stop is the test.  This is also what PLAN-sema2.md wants for
   the parser's questions.
3. **`Storage` that can be sealed** (rows 2-6, 8).  Tables in reserved address space; maps
   replaced by index tables with an own and a base level; scopes with a base part and a
   unit part; in-place writes through one `edit` that copies into a sparse overlay.  The
   seal checker (`mprotect` and a handler that names the writer) comes back as a test mode
   before any thread is involved.  Budget: the front end's instruction gate, +0.5 %.
4. **`-fcxx-prefix=` again**, meaning `-include`, with the preprocessor half that is still in
   `pp/` and the include check on from the start; `src/test/cxx/prefix` of `289b103f21` as
   the suite, registered in vtest this time.
5. **vbuild's choice of headers**, system headers first (87 % of Skia's included lines, no
   project context, and where early instantiation is allowed).
6. Then D, and only with numbers from 4 and 5 the question of E.

Not recommended now: E first, because it failed by replay and its loading design needs
row 10 and build-wide identifiers before the first measurement; F, until someone needs PCH
speed without vbuild.

**Revised the same day**, when the order was planned with simplicity as the rule
([PLAN-header-sharing.md](PLAN-header-sharing.md)): B comes before step 3.  The fork needs
no change to `Storage`, proves the stop, the include check and vbuild's choice of headers
on sema2, and is the reference that a threaded version is tested against, as it was in
attempt 10.  Step 3 is then a decision taken with B's numbers (HS6), not a prerequisite.

If step 3 is judged too large for what sema2 still has to finish, the honest alternative is
A plus deleting the leftovers, not B.

## 8. Decisions for the owner

- **D1. Whether header sharing is rebuilt now or after sema2's gates.**  Steps 1 and 2 are
  worth doing either way.  Step 3 changes `Storage`, and costs less the earlier it is done.
- **D2. The leftovers of R24-168.**  Recommended: keep the preprocessor's part (`main_enter`,
  `prefix_share`, `prefix_hide`: it is the include check and is complete), delete
  `share_from` in the lexer and parser and `copy_on_access` (they copy, which step 3
  replaces).
- **D3. What the file means.**  Recommended as before: `-include PREFIX`, with the include
  check turning a use of what the file did not include into a compile without the prefix,
  and the unchecked cases of 3.8 listed as known.
- **D4. Threads or processes.**  Recommended: threads, since vbuild is one process and a
  fork of it deadlocked; measure again above load 8 before the forked path is refused for
  good.
- **D5. Declaration replay in C and PCH recipes** (STATUS.md's open decision).  This research
  gives no reason to keep replay: its design lost twice (3.2, 3.4).  PCH recipes cost little
  and are the command line an image or a shared prefix would hang on.

## Sources

| Commit | What |
|---|---|
| `8d82917fa0` | `doc/PLAN-cxx-snapshot.md`: the fork plan, CS0-CS11, the six mechanisms compared |
| `43a9c0ea3d^` | `doc/RESEARCH-compile-server.md` (prior art: zapcc, Bothner, Tromey, rustc, Swift), `doc/quality/MEASURE-replay.md`, `doc/review/quality-cc-cache.md` |
| `bfc7d69ee6^` | `doc/PLAN-fas2.md`: the header cache and declaration cache on the kernel |
| `d0c91cc52e` | `doc/PLAN-header-units.md`, first form: units by replay, the prelude, the fork measured |
| `dddf809e4e` | `doc/PLAN-shared-image.md`: the seal checker, frozen tables, the ceiling of threads |
| `99405e1933` | `doc/RESEARCH-header-units.md`, `doc/RESEARCH-40x-feasibility.md` |
| `9fc5004b8c` | `doc/PLAN-header-units.md`, last form: threads against fork, what a unit changes, the include check |
| `951b21736d` | the Skia numbers of 2026-12-21 |
| `289b103f21` | the last tree with the shared prefix and its tests |
