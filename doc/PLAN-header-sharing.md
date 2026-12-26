# Header sharing on sema2 (steps HS0-HS6)

Status (2026-12-26): a proposal; HS0 is measured, nothing else is started.  Why these steps and
not others is [RESEARCH-header-sharing.md](RESEARCH-header-sharing.md); what the feature was
before it was deleted is [PLAN-cxx-prefix.md](PLAN-cxx-prefix.md).  Update a step's status here.

Goal: the headers that the files of a build share are analysed once per build.  Reference
point: cold Skia `libskia.a` in 6.1-6.5 s on six cores, which the first analysis reached on
2026-12-21 and main lost on 2026-12-25.

## Rules of this plan

Simplicity first, then speed, each held by a test:

1. **One meaning.**  `-fcxx-prefix=P x.cpp` is `-include P x.cpp`.  Nothing else is defined.
2. **One mechanism at a time.**  The first one is the one that needs no change to the
   analysis' storage: a process that has analysed the prefix forks a child per file.  A
   second mechanism (threads over sealed tables) is built only if HS6's numbers ask for it.
3. **No list of state.**  Nothing in this plan enumerates the members of `Storage`, `Context`
   or the parser.  A step that would need such a list is the wrong step.
4. **No option that tunes.**  No environment variables, no levels.  A file takes the prefix
   or is compiled alone, and vbuild says which and why.
5. **A fallback is a compile without the prefix**, never another meaning.
6. **Every step has an identity test and a number**, and a compile without a prefix costs no
   more than today: the front end's instruction gate, +0.5 %.
7. **Not built unless measured to pay:** early instantiation at the boundary, lowering that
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

## HS1. The stop.  Status: not started.

The analysis is already a loop over top-level declarations
(`sema2/rules/basic/translation-unit.cpp`: `sequence_declaration` per declaration, then
`end_of_translation_unit`), and the parser still has the two halves
(`Parser::prefix_declarations`, then `translation_unit` with `unit_begun`), as the
preprocessor has `pp::main_enter`.  What is missing is the driver between them.

- `-fcxx-prefix=P`: preprocess and parse P's declarations, analyse them, call a boundary
  hook, enter the main file, parse and analyse the rest, end the unit, lower.  One process,
  nothing shared yet.
- `Analysis` gets the two calls this needs (`declarations(range)`, `finish()`) in place of
  `translation_unit()`; a compile without a prefix is the same two calls with an empty
  first range, so there is one path.
- At the boundary the analysis asserts it is at rest (no declaration being analysed, no
  open scope but the global one).

*Identity:* objects byte for byte those of `-include P`, over `cxx-run` with each test's own
system includes as P, and the three cases of `src/test/cxx/prefix` at `289b103f21`; a vtest
suite, registered.  *Number:* instructions equal to `-include P`'s within 0.1 %.
*Risk:* a rule that reads past its declaration (the first analysis had one,
`allocation_names_spelled`); the identity test finds it.

## HS2. What a file pays after the boundary.  Status: not started.

Measured, then fixed only where it shows: instructions from the boundary hook to exit for a
file with an empty `main` on the ten-header prefix.  Today's bound from HS0 is 5.6 M with
the headers analysed in the same process.

- Suspects, from the earlier attempts and the source: `end_of_translation_unit`
  (`define_used`, `check_used`), the tables sized by the number of declarations
  (`symbols`, `locals`, `units`, two of debug information), the walk in `Lowering::scope`,
  teardown (a child must exit without destroying the prefix).
- *Number:* at most 10 M instructions for the empty file; each fix is kept only if it moves
  that number and leaves HS1's identity.

This is where the research's "lowering by use" went: one measurement, and changes only if
it finds something.

## HS3. Fork at the boundary.  Status: not started.

A single-threaded process takes the first job of a group to the boundary and forks a child
per job; the child retargets the job (main file, output, depfile, debug name) and goes on
from HS1's hook.  vbuild starts one such process per group and sends it jobs.  This is
`vbuild --prefix-server` of `289b103f21` (`src/bin/vbuild/server.cpp` there, about 200
lines) with the driver's retargeting, which went with it.

- The server makes no threads, so the fork is safe; vbuild itself is threaded and never
  forks with a prefix in it (that is what deadlocked on 2026-12-21).
- Before each fork, every path the prefix asked about is checked by device, inode, size and
  mtime; a prefix that expanded `__DATE__`, `__TIME__`, `__TIMESTAMP__` or `__BASE_FILE__`
  is refused (the open "CS5, the rest").
- A child that fails for any reason is compiled again alone, and its diagnostics come from
  that compile.

*Identity:* every object byte for byte HS1's with the same prefix, at `-O0` and `-O2`, one
child at a time and six; also under ASan.  *Numbers:* Stockfish and Skia `src/core` with an
explicit prefix: instructions, CPU with system time apart, wall at `-j 6`, a child's private
dirty memory.

## HS4. The include check.  Status: not started.

Without it a file that lacks an `#include` compiles, and an overload of a header it never
included can be chosen silently.  The preprocessor's half is in the tree and complete
(`prefix_hide`, and the hooks that show a file when the unit includes it); the analysis'
half is new.

- A declaration made before the boundary knows its file; after the boundary a file is
  hidden until the unit's own includes reach it.
- **One test in one place**: where name lookup hands out what it found
  (`NameLookup::in_scope`).  A result made only of hidden declarations, a chosen function
  or specialization that is hidden, or a class whose completing definition is hidden, ends
  the compile with "not transparent", and the file is compiled alone (rule 5).
- What the first version could not see stays listed, not papered over: a default argument
  a hidden redeclaration adds, lookups from instantiations at the unit's end.

*Identity:* a case per row of PLAN-cxx-prefix.md's table of differences, each of whose
output is that of the compile without a prefix.  *Numbers:* fallbacks on Stockfish, json
and Skia (the first analysis: 24 of 496 on Skia, 17 of them a macro the prefix must not
see); the check's cost in a child, under 1 %.

## HS5. vbuild chooses the prefix.  Status: not started.

- A group is the compiles with the same options.  Its prefix is the headers at least ten of
  its files reach, **system headers first**: 87 % of Skia's included lines, no project
  context, and no row 5 (a header that makes every file emit something).  Project headers
  are a second measurement, not part of this step.
- Chosen in the build itself, from the compiler's own `-M` of the sources as vcc jobs; no
  log of an earlier build and no "compiled alone once" gate, so a cold build shares.
- The whole prefix is tried first; a header that does not fit is the one the first error's
  include chain names, and is dropped.

*Identity:* `vbuild` and `ninja` build the same targets with equal defined symbols and
sizes per object, and the programs run (Stockfish's `bench` node count).
*Number:* cold Skia `libskia.a`, `-j 6`: at most 6.5 s, the reference point.

## HS6. Decide on threads.  Status: not started.

With HS3-HS5's numbers, one decision: build the second mechanism or stop.  Build it only if

- the forks' system time is above a fifth of the build's CPU at the `-j` in use, or
- a host without a cheap fork must share (Windows).

If so, the work is section 6 of the research (tables in reserved address space, maps as
two-level index tables, scopes with a base part, writes through one `edit`), validated by
"objects identical to HS3's", which is why HS3 comes first and stays as the reference.
If not, the leftovers that only threads would use (`share_from` in the lexer and parser,
`OwnedObjects::copy_on_access`, `StableArray::share_base`) are deleted (TODO.md, R24-168).

## Order and size

HS1 and HS2 are the spine and are small: the driver, two calls on `Analysis`, a test suite.
HS3 is one file and the retargeting.  HS4 is the only step inside the analysis' rules.  HS5
is `prefix.cpp` and `scan.cpp` of `289b103f21` (1,230 lines) cut to what one mode needs.
Stop after HS3 if a child's cost is not within twice HS2's bound plus the file's own work.

## Decisions for the owner

- **D1. Fork first.**  The research recommended threads over a sealed `Storage` first; with
  simplicity as the rule, and HS0 showing nothing else to fix on the way, the fork is the
  shorter road to the same numbers and becomes the reference the threads are tested
  against.  It was removed twice for reasons that were not its own (vccd, the first
  analysis).
- **D2. Linux and macOS only until HS6.**
- **D3. System headers only until HS4 has run on three projects without a miss.**
