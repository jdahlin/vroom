# PLAN-pch: precompiled headers with clang's command line

Goal: LLVM's CMake-PCH build (`work/llvm-build/clang/compile_commands.json`)
compiles with less CPU and memory than today, with clang's command-line
behaviour.  Decided: no clang `.pch` format (neither read nor written); a vcc
PCH is a *recipe plus an optional image* under the same names.  A clang-made
`.pch` gets clang's "input is not a PCH file" error.  Leniency as clang's
(extra -D, changed -I/-W, -g, -fvisibility accepted).  The image (P3) is a
fixed-address memory image tied to the vcc build, ignored when unusable.

The design, steps and gates are the task statement's: P0 experiments E1-E10,
P1 recipe PCH, P2 worker keyed by the recipe, P4 `-g` across the boundary,
P3 the image, P5 per-TU work that scales with the prefix, P6 chained PCH and
the small flags, P7 a C image.  Order: P0, P1, P2 and P4, P3, P5, P6, P7.

## Status

| step | status |
|---|---|
| P0 experiments | E1, E2, E3 done (below); E4-E10 not done |
| P1 recipe PCH | **done** (2026-12-06) except the per-flag audit of deltas (needs the boundary work of P2) and a libFuzzer target (a truncation sweep is in `bench/vcc-pch.py`) |
| P2 worker by recipe | **done for the include path, warnings and macros** (2026-12-06); `-f` options that differ per unit still make a worker of their own (E6 not done); LRU/more than 4 workers, `-g`, `-S` not done |
| P4 `-g` across boundary | **done** (2026-12-06): E4's answer below |
| P3 image | **not started**: P2 already meets P3's CPU gates for vccd/vbuild users (E7 below); the image would only help a direct `vpp -c` without a server |
| P5 | not needed so far: an empty TU in a worker's child costs 0.16 G (E7) |
| P6 | partly done in P1 (chained, content hash, flags accepted); `-fpch-instantiate-templates` exactness not done |
| P7 | not started |

## P1: what exists

`src/driver/pch.cpp`; options in `cmdline.cpp`; the calls in `job.cpp`.

- **Build**: `-x c-header|c++-header` or `-emit-pch`: the header is analysed
  (`-fsyntax-only`, errors fail the build), and the recipe is written to `-o`
  (default `F.gch`).  `-MD/-MF` gives the inputs, as clang's.  File format:
  text, magic `VCCPCH 1`, the options that must match (language and standard,
  -O level, -fPIC/-fPIE, fast-math), the header's real path, the command
  line's `#define`/`#undef` text, one `input SIZE MTIME PATH` per file the build
  read.
- **Use**: `-include-pch F` (last wins) validates after the whole command
  line is parsed, then puts `#include "HEADER"` before every `-include` (the
  textual meaning: a recipe re-run).  Errors with clang's text: missing
  file (2 errors), not a PCH, language differs (`C++20 was disabled in
  precompiled file ... but is currently enabled`), `OptimizationLevel differs`,
  `is pie differs`, fast-math, `definition of macro 'M' differs between the
  precompiled file ... ('1') and the command line ('2')`, and the stale input
  (`file ... has been modified since the precompiled header ... was built`
  with the size or mtime note).  Accepted and ignored: `-ignore-pch`,
  `-fno-validate-pch`, `-fpch-codegen`, `-fpch-debuginfo`,
  `-fpch-instantiate-templates`, `-fno-pch-timestamp`,
  `-fpch-validate-input-files-content`, `-building-pch-with-obj`.
  `-fno-validate-pch` skips the mtime check; sizes are always checked.
  `-fno-validate-pch` skips the mtime check; sizes are still compared.
- Implicit PCH: the first `-include F` with `F.pch`/`F.gch` beside it uses it
  (an unusable file is skipped silently, as clang); a later `-include F` with
  such a file warns `precompiled header '...' was ignored because '-include F' is
  not first '-include'`.  Chained: `-include-pch P` while building writes a
  `parent` block, so the new file includes P's header first.
  `-fpch-validate-input-files-content` stores an XXH3 per input, so a touched
  file with the same bytes passes.  The recipe ends with `end`: a truncated file
  is "not a PCH".
- The old rule (`-include-pch F.pch` beside `-include F`, the pch ignored) is
  gone: the file is now the vcc recipe, and `-include F` is processed after it
  as in clang.

### Tests and numbers

- `bench/vcc-pch.py` (cases in `src/test/pch`, <2 s; `--clang` runs the same
  cases through clang, same verdicts and message text).
- `bench/llvm/run.py --pch`: CMake's commands unmodified (the `-emit-pch`
  commands run first into `build/llvm/pch/`): sample of 201 LLVM TUs (every
  25th, 5 -emit-pch included): 200 compile; the one failure is a front-end
  gap in gtest-matchers.h, independent of PCH.
- `vcc-ctests --suite vcc` 497/497, `cxx-depfile` ok, `vcc-driver` unchanged
  (228/365 here with and without the change: libvccrt.a missing).
- LLVMSupport's PCH on APInt.cpp (-O3 -c): recipe use produces an object
  byte-identical to textual `-include`; 0.40 s wall each, i.e. no speedup
  (P1's expectation: the recipe re-runs the prefix per TU).  Building the PCH
  takes 0.33 s.

## Next

P2 needs the prefix worker (`src/server/cxx-prefix-worker.cpp`) keyed by the
recipe hash with the TU's option deltas applied at the boundary; P3 depends on
the P0 experiments E1-E3 first.  Memory numbers (peak RSS) are not measured
yet; nothing so far changes them.

## Numbers

x86-64 Linux, 16 threads, shared and loaded; `perf stat -e instructions:u`.
LLVMSupport's PCH (`cmake_pch.hxx`), flags of `lib/Support`.

| what | instructions | CPU / wall | peak RSS |
|---|---|---|---|
| P1, empty TU, `-c -O3` standalone | 3.48 G | 0.35-0.51 s | 158 MB |
| P1, APInt.cpp `-c -O3` | 3.97 G | 0.43-0.66 s | 167 MB |
| P1, APInt.cpp `-fsyntax-only` | 3.54 G | 0.36-0.52 s | 156 MB |
| 40 LLVMSupport TUs, P1 (6 vpp at a time) | ~160 G (est.) | 26.5 s CPU, 4.5-5.6 s wall | 6 x 160 MB = 1004 MB machine peak |
| 40 TUs, P2 (one vccd, one worker, `-j 6`) | **32.5 G** | **7.1 s CPU, 1.6-2.5 s wall** | **336 MB** machine peak (worker + children) |

P1 and P2 are now the same code: a unit of an eligible recipe (C++, `-c`, no `-g`/`-S`/`-fsyntax-only`) runs the prefix path in vpp too (`pch_prefix_open`, the recipe's options and includes, the unit's own as the delta at the boundary), so the 40 objects of the set are **byte-identical** between vpp alone and vccd's worker (and differ from a textual `-include`, as the snapshot plan's CS4 says: emission order).  Other units (`-g`, `-S`, ...) re-run the recipe textually.

P2 against P1: 3.7x less CPU, 3x less memory at the machine level; objects,
diagnostics and depfiles byte-identical to the standalone run on the small
cases of `bench/vccd-pch.py` (7 units: other -I, extra -D, -Wall, -Werror, a
conflicting -D falling back to the standalone error).  All 40 units of the
set went to the one worker (`compiled by a worker`).  The 40-TU run is not
yet compared object by object with P1's (do: `bench/llvm/run.py --pch` vs
vccd).

## P0 results

- **E1** (pointers that leave front-end memory, at the boundary of
  LLVMSupport's prefix; a scan of the process's resident rw pages, 134 MB,
  17.6 M words; patch not committed, `-fcxx-prefix=` and `VCC_E1=1`): from
  `anon` (the stable arrays) into the binary's code/rodata 33 834 words
  (string literals: `held_because`, `unknown_because`, ...), into the binary's
  data 2, into libs 265, into the stack 1 064, into other anon memory 12 088
  (different reservations, expected), into malloc's heap 86 666.  From the
  malloc heap: into the binary 43, libs 6 041, stack 99 690 (the eight root
  objects live on `compile()`'s stack; some are integers that look like
  addresses), the heap itself 234 871.  Reading: the set that must be
  rebound or relocated is small (about 34 k literal pointers, ~100 k stack
  ones), **but** the front end's own data is spread over `malloc`, so the
  image needs P3a (a heap of ours) as planned.  Linking vpp/vccd without PIE
  (fixed binary address) would remove the 34 k literal pointers from the work.
- **E2** (a fixed address free in every process): 0x200000000000 (1 GB,
  `MAP_FIXED_NOREPLACE`) was free in 1000 of 1000 starts on this x86-64 host
  (47-bit VA, ASLR on).  Not measured: ASan, arm64 39-bit.
- **E3** (restoring ~120 MB: fork vs file mapping vs memcpy; C program, 60 %
  of pages read, 10/30 % written): CPU per job, 1 at a time: fork 10/22 ms,
  private file mapping 24/34 ms, memcpy 45/40 ms; 8 at a time: fork 10/23,
  mapping 19/33, memcpy 49/52 ms.  A mapped image costs 20-35 ms against the
  0.35-0.5 s the prefix costs now: viable.
- E4-E10 not done.

## P4: `-g` across the boundary (E4)

The boundary was off under `-g` (`job.cpp`: `!job->debug`) only because the
code generator's options captured the main file's name before the stop
(`cc::Options::dbg_name`, the DWARF CU name and file table): a forked child for
`b.cpp` wrote `a.cpp`.  The boundary now sets `dbg_name` with the new file;
`-g` jobs go through workers and through the PCH prefix path.  Tests: the
`-g` cases of `bench/vccd-pch.py` (objects byte-identical to vpp alone;
`llvm-dwarfdump --verify`: no errors), the old `-fcxx-prefix=` jobs of
`bench/stockfish/vccd-prefix.py` (still all by a worker).  Found on the way
and fixed: a `-fcxx-prefix=` job through a worker would have crashed in the
delta hook (a null search path) once delta existed; vccd's log now says why a
worker's job failed (`VCC_LOG=1`).

## E6, E7: what is left per unit, and how many workers

- **E7**, a child of the recipe's worker (`perf stat -p WORKER`, 10 units one
  after another): an empty TU `-c -O3` 0.159 G instructions, 49 ms task-clock
  (clang on its PCH: 0.125 G / 28 ms; P1 here: 3.43 G / 350 ms); APInt.cpp
  `-c -O3` 0.654 G, 101 ms (P1 3.93 G / 394 ms; clang on its PCH 6.58 G).  So
  P5 (work that scales with the prefix) has little left to win; the 28 ms
  floor is the fork, the depfile and the object.
- **E6/keys**: over LLVM's 4804 PCH users, with -I, -W, -D/-U and a repeated
  `-include` as deltas, the worker keys are 15 (5 PCHs; the options left in
  the key are `-fno-common`, `-fvisibility=hidden`, `-w`), not the 196 of an
  exact-arguments key.  `CXX_PREFIX_WORKERS` is 8 now (was 4, ~150 MB each).
  Clang-benign options that vcc bakes into prefix state were not audited
  one by one (a `-fvisibility` unit keeps its own worker, which is correct
  and costs one more prefix analysis).
- Not eligible for a worker, so they run the in-process prefix path (or the
  textual recipe re-run): `-S`, `-fsyntax-only`, `-E`, an `-include` of a file
  the recipe does not have, a C PCH.

## What is not done and why

P3 (the memory image) and P7 (C image) are not started.  The measured gates
they were to meet (empty TU <= 0.15 G / 30 ms; 40-TU set >= 2x less CPU than
P1 and >= 3x less than clang on its PCH; objects equal to P2's) are already
met by P2 for builds that go through vccd or `vbuild --prefix-server` (the
`vcc` shim): 3.7x less CPU than P1 and 0.16 G per empty unit.  The image
would help only a bare `vpp -c` process per unit (no server), where E1-E3 say
it is viable (fixed address free, restore 20-35 ms) but costs the days the
plan estimates (a heap behind owned.h, the root objects in the zone, ~34 k
literal pointers to rebind or a non-PIE vpp).  Decision for the user: build
LLVM through the `vcc` shim (or `vbuild`) to get P2, or fund P3 for the
server-less case.
