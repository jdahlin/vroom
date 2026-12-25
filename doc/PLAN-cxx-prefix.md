# Sharing a header prefix between C++ files

Status (2026-12-25): removed.  It was built on the first C++ analysis and went with it; `-fcxx-prefix=` and `vbuild
--shared-prefix` are errors.  The code is at commit `289b103f21`.  What follows describes it as it was, for whoever builds
it again on `sema2/`.  This replaces `PLAN-cxx-snapshot.md`: of its steps
CS1-CS8 the parts below are open, the rest is done or no longer applies (vccd, which ran
the workers, is gone); git history has its measurements.

## What it is

`v++ -fcxx-prefix=P x.cpp` means exactly what `v++ -include P x.cpp` means: a meaning
clang has too, so clang stays the reference (`vtest cxx-prefix`).  `vbuild
--shared-prefix` ([PLAN-build.md](PLAN-build.md)) uses it: one process analyses the
headers that at least ten files of a group share, and forks a child per file.  It finds
the headers from the files' `#include` lines and drops the ones that do not compile
together.  A file whose declarations come too late for `-fcxx-prefix-early` is compiled
again without the prefix.  Symbols and code of the prefix are made only when the file
uses them ([OPTIMIZATION.md](OPTIMIZATION.md)).

## What differs from the file's own includes

`-include P` is not what the file asked for.  Nothing detects these today:

| | Difference | Example |
|---|---|---|
| 1 | Names of headers the file never included are visible | a missing `#include` is accepted; another overload matches better |
| 2 | The prefix comes before the file's own macros | `#define _GNU_SOURCE` no longer reaches the header |
| 3 | An include inside a scope or with a pragma open | `extern "C" { #include ... }`, `#pragma pack` |
| 4 | Order of labels and functions in the object | never the same bytes as without a prefix; not a change of meaning |
| 5 | What a header makes every file emit | a namespace-scope variable with a dynamic initializer in 14 Stockfish files that do not include its header |

## Open

- **CS9. Detect and fall back.**  A child knows the files its own includes reach.  It
  reports "not transparent", and the file is compiled without the prefix, when its own
  text defines or undefines a macro the prefix spells before including a prefix file;
  uses a macro, names an entity, selects an overload or specialization, or needs a class
  complete, whose declaration is in a file it has not reached; or includes a prefix file
  inside a scope or with pragma state open.  *Validate:* a case in
  `src/test/cxx/prefix` for each row above, whose output equals the compile without a
  prefix; no fallback in Stockfish and nlohmann/json.
- **CS10. Project headers.**  A prefix with a header of row 5 must be refused or
  filtered.  Measured on Stockfish (2026-11-27): 33.1 G instructions with the system
  headers, 25.8 G with the project's as well; 13 of 23 files got symbols they did not
  have, and the program's node count stayed clang's.  *Validate:* equal defined symbols
  with and without.
- **CS3, the rest.**  With the prefix, two Stockfish files at `-O0` (`position.cpp`,
  `uci.cpp`) did not define the symbols they define with their own includes (2026-11-27);
  not looked into.
- **CS5, the rest.**  A prefix that expands `__DATE__` or `__TIME__` must be refused, or its
  files compiled without it: they get the prefix's time, not their own.  Nothing checks it
  (found by reading; `v++ -fcxx-prefix=` accepts such a header).
- **CS11. A registered test of `vbuild --shared-prefix`.**
- **`sema2`** needs the same stop between the prefix and the file, or the feature goes
  when it becomes the default ([PLAN-sema2-migration.md](PLAN-sema2-migration.md)).

## Decisions for the owner

These were asked and not answered; the recommendation is what the code does today
unless it says otherwise.

- **D1. What "30 times faster than clang" measures.**  Sharing every header leaves the
  files' own text and code generation, which alone are above a thirtieth of clang's
  CPU.  Recommended: 10 times for the CPU of a cold build with this; 30 times needs a
  faster back end, or is measured on rebuilds.
- **D3. Explicit or transparent.**  Recommended: only when asked for (`--shared-prefix`)
  until CS9 has run on three projects without a miss.
- **D5. What "the same" means against a build without a prefix.**  Recommended: equal
  defined symbols and sizes and the program's behaviour, since bytes cannot be equal.
- **D7. `-MD`.**  Recommended: every file of the prefix, as clang with `-include`.
- **D9. Project headers.**  Recommended: only after CS9.  `vbuild` already takes them.

D2 (worker processes), D4 (where the list comes from), D6 (how often files are checked)
and D8 (diagnostics) were settled by how `vbuild` does it.
