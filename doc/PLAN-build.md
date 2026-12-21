# vbuild: a Ninja replacement that knows it is compiling

Note: the header-units record, `src/scripts/build/` and
`src/scripts/stockfish/gen-ninja.py`, which sections below refer to, are not in
the tree (the B5 exploration, PR #849).

**Goal:** `vbuild`, a drop-in `ninja` binary that reads `build.ninja` (from
CMake, GN, Meson or our own generator) and builds it faster than
`ninja` + clang by knowing what its edges are: it compiles C and C++
in-process with vcc, schedules translation units by cost and shared headers,
starts linking while objects are still being compiled, and links with vlink
in-process.  The first target is a cold build; incremental linking and
in-place replacement in a running program come later, on top of the same
design.

**Why:** Ninja and make come from the model where a compiler is a process
that starts from nothing, reads one file and exits.  The executor knows
nothing about cost, memory, headers or linking, and the compiler knows
nothing about the rest of the build.  A program that is both can share work
across translation units, schedule against measured cost and memory instead
of `-j`, and overlap phases Ninja keeps apart.  vccd showed parts of this for
the kernel (a server, shared header work, in-process links); vbuild is a new
design for Ninja-generated builds, not an extension of vccd.

**Not in this plan (for now):** incremental linking and hot reload (later
steps, sketched below so the cold design does not exclude them), sharing the
store between machines and remote execution (the format keeps that possible),
a persistent daemon (first version: everything in the `vbuild` process), and
WebKit/Chromium themselves (the memory design is for their scale; they are
not targets until the C++ front end compiles them).

## Decisions (interview with the user, 2026-11-30)

| Question | Decision |
|---|---|
| AGENTS.md's "Do not replace make" | Outdated in spirit for this work: **we are replacing ninja.**  The rule stays for kbuild (make drives the kernel build); AGENTS.md says so. |
| Order of projects | Start small: **Stockfish, then Skia**; then OpenTTD (CMake), V8, and only later WebKit/Chromium. |
| TUs vcc refuses | **Failure: the build stops.**  No clang fallback.  A project is a target once vcc compiles all of it. |
| Baseline | **`ninja` + clang** (what users have today), same build.ninja, same flags. |
| Stockfish, which has only a Makefile | A script **generates build.ninja** from Stockfish's sources and flags. |
| Ninja's feature set | The user is not attached to Ninja's architecture: read its input, then decide per construct how to map it to fast compilation.  Do not copy Ninja's internals; do not build on today's vccd either (it is a proof of concept to learn from). |
| Non-compile edges | Depends on what they run: commands that run often are **implemented inline** (as vccd did for fixdep, ar, nm, objcopy).  A **shell-parsing mode inside vbuild** for recipe command lines is acceptable; anything it cannot handle goes to `/bin/sh -c`. |
| Interface | **Drop-in `ninja` binary**: same command line and output, so `CMAKE_MAKE_PROGRAM`, GN and Meson point at it unchanged. |
| Program and daemon | **A new program, `vbuild`** (also run as `ninja` through argv[0]).  It links the compiler, assembler, linker and archiver as libraries.  **In-process first:** the whole build runs in the `vbuild` process; a persistent daemon comes only when cross-run caches need one. |
| Store | **Per build directory** (`.vbuild/` beside `build.ninja`), content-addressed, mmap'd.  Deleting the build directory forgets everything. |
| Remote store / execution | **Not now, keep open:** keys and formats are machine-independent (no absolute paths or inode numbers in a key). |
| Debug information | **Whatever the flags say:** output as clang's for the same flags, no forced split DWARF. |
| Scheduler | **vbuild gets its own scheduler**, replacing `vtask` inside vbuild only; vccd, `v++ --batch` and vlink keep `vtask`. |
| Cold build | **True cold: an empty store** and an empty build directory.  Reuse across runs is measured separately in a later step. |
| Incremental link and hot reload | **Later; focus on cold first.**  Platform to be decided then. |
| First gate | **Cold build time** vs `ninja` + clang, and a **peak memory report** (per TU, per shared cache, whole process) on every run. |

## Starting point (2026-11-30)

- vcc compiles C fully and C++ partly (`src/frontend/cplusplus/`).
  `src/scripts/stockfish/run.py` builds Stockfish 17.1 TU by TU with `v++ -x c++
  -c`; whether every TU compiles today is measured in B0.
- vccd runs the kernel build behind make: in-process compiles, shared header
  state, vlink in-process, fixdep, ar, nm and objcopy inline, vsh for kbuild's
  recipe subset.  Its lessons carry over; its code is reused only where it
  fits as a library.
- vlink links ELF (arm64, x86-64), Mach-O (vld) and PE; `ld_main` already runs
  in-process with its own `struct ld_context`.
- `port/task.h` (`vtask`) is the shared pool and CPU budget; it has no memory
  budget or priorities.

## Design

### Input: build.ninja as a graph, not as instructions
vbuild parses the whole manifest (`include`, `subninja`, rules, variables,
`build` edges, `default`, `pool`, `phony`) into a graph and then classifies
every edge by its expanded command:

| Kind | Recognised by | Run as |
|---|---|---|
| compile | a clang/gcc-like driver with `-c` (or `-S`, `-E`), one source | a vcc job in-process; its depfile is produced, not read back |
| link | a driver or `ld`/`ld.lld` with objects and archives, `-o` | vlink in-process, started early (below) |
| archive | `ar`/`llvm-ar` | vcc's archiver inline |
| known tool | `nm`, `objcopy`, `strip`, `cp`, `touch`, `mkdir`, `rm`, `stamp` scripts... | inline |
| shell | anything else | vbuild's shell mode if it parses, else `/bin/sh -c` |

A command line vbuild does not understand is never guessed at: it runs as
Ninja would run it.  For compile edges whose driver is not vcc's (a CMake
project configured with clang), vbuild maps the clang command line to a vcc
job; flags vcc does not support fail the build, as refusals do.

Which Ninja constructs vbuild implements, and how, is settled in B1 by reading
what the target projects' manifests actually use (Ninja's manual for the
semantics), not by porting Ninja.  Known needs: `deps = gcc`/`depfile`,
`restat`, `generator` and regeneration of build.ninja, pools including
`console`, `dyndep` (CMake's C++20 modules), `phony`, and the `-t` tools
CMake and editors call (`-t restat`, `-t compdb`, `-t clean`, `-t recompact`).

### Scheduling
- **Costs from measurement:** each edge's time and peak memory from the
  previous run (`.vbuild/`), else an estimate (source size, include count).
  The first cold build has no history; it still schedules by the graph.
- **Critical path first:** edges on the longest path to a final output start
  first; a link's inputs go before work nothing waits on.
- **Locality:** TUs with the same prefix configuration (same flags, same
  leading includes) run close together so a shared header state is used while
  it is hot, then released.
- **Admission by memory:** a job starts only if its expected peak fits the
  budget (default: a fraction of physical memory, a flag to set it).  This
  replaces `-j` as the real limit; `-j N` is still honoured as a cap.
- **One budget** for compiles, links and inline tools, with priorities; the
  scheduler is vbuild's own (not `vtask`), designed for edges with cost,
  memory and priority.

### Compile-to-link pipelining
The link of an executable starts when its first object is ready: inputs are
read and symbols resolved as objects arrive, and layout and writing start when
the last one is in.  Objects stay in memory (the store) and are written to
the build directory only where something else reads the file: an edge vbuild
does not run inline, or the user's request (`-t` or a flag).

### Shared state across TUs
Header states (prefix snapshots), the declaration cache and C++ template
instantiations are shared by TUs with the same configuration within one run.
What can be shared, under which key, and what it costs in memory is measured
first (B0) before it is built.

### Store and memory
- `.vbuild/` holds a content-addressed store: each entry keyed by a hash of
  its inputs (contents, not mtimes; flags; vcc's version), mmap'd so the page
  cache does the paging.
- Hot in memory: the snapshots in use, the ASTs of TUs being compiled, the
  symbol table of a running link.  Cold or finished: in the store.
- Eviction by remaining reuse (the scheduler knows how many queued TUs need a
  snapshot), not by recency.
- Dirtiness uses content hashes; mtimes are only a fast check.

### Later: incremental linking and in-place replacement
Kept possible, not built now: stable per-function identity across builds,
padded layout with slack per section, calls between objects through a
patchable table, the previous link's layout kept in the store.  Hot reload
pushes changed functions into a running process through the same table.

## Steps

### B0: measure before building
On Stockfish and Skia, with clang and with vcc (`v++`) per TU:
- every TU's compile time and peak RSS, and the time of each link;
- how many distinct prefix configurations there are and how large a header
  snapshot is for each;
- the critical path of the graph against the total work (how much a better
  schedule can win at all);
- `ninja` + clang cold build time and peak memory: the baseline.
Then the same numbers for a sample of V8 TUs, to extrapolate the memory design
to V8 and Chromium scale.
Also: how much preprocessing and parsing two TUs have in common, and how
much of that can be shared with certainty (`src/scripts/build/tu-overlap.py`,
below).
**Validation:** a report in this file (Measurements); the scripts in
`src/scripts/build/`.  **Status:** started 2026-11-30: the overlap tool with the header-unit
check, the baseline cold build of Stockfish, peak memory per edge (`-d
report=`); numbers below.  Not yet: the memory of a parsed state per unit,
V8's per-TU memory, why "expands otherwise".

### B1: Stockfish's build.ninja and the manifest reader
- `src/scripts/stockfish/gen-ninja.py`: build.ninja from Stockfish's sources and
  flags (compile edges, link edge), checked against `make`'s commands.
- vbuild reads build.ninja (Stockfish's, Skia's GN output, OpenTTD's CMake
  output), builds the graph and prints what it understood (`-t graph`-like
  dump); a survey of which constructs the three use.
**Validation:** the parsed graph equals `ninja -t commands` / `-t query` on
the three manifests.  **Status:** prototype 2026-11-30: `gen-ninja.py`
written; `src/bin/vbuild/` reads Stockfish's, OpenTTD's (CMake) and V8's
(GN) manifests; `-t classify` sorts the edges.  Not yet compared with
`ninja -t commands` mechanically.

### B2: run any graph correctly
Execute the graph with every edge as a subprocess, Ninja's semantics: dirty
checking, depfiles, `restat`, pools, regeneration, `-k`, `-n`, `-v`, exit
codes and output as Ninja's.
**Validation:** Stockfish, Skia (and OpenTTD's CMake build) built by vbuild
produce the same outputs as by `ninja`; no-op rebuild runs nothing; Ninja's
behaviour on small manifests (a test directory of edge cases) matches.
**Status:** prototype 2026-11-30: subprocess executor with ninja's dirty
rules (mtime, command hash in `.vbuild/log`, depfiles, `deps = gcc`),
pools, console, regeneration of the manifest, critical-path order from the
log's durations, `-C -f -j -k -n -v -d explain -d report=FILE -t
commands|compdb|targets|classify`.  Builds Stockfish to the same binary as
ninja; a touched header rebuilds the same 10 TUs; a second run does
nothing.  Not yet: `dyndep`, validations' scheduling, the edge-case
suite, ninja's terminal status line.

### B3: compiles and links in-process
Compile edges become vcc jobs, links vlink, archives and known tools inline;
the shell mode for recipe lines.  A refused TU stops the build.
**Validation:** Stockfish built by vbuild: `bench` node count equals the
clang build's; Skia's tests pass; both report the time and peak-memory
numbers of the first gate.  **Status:** compiles in-process 2026-11-30:
vbuild links the compiler's objects (as v++ does) and runs a compile edge
(a clang/gcc/vcc command with `-c`, `-S` or `-E`, after CMake's `cd DIR &&`)
as `driver_job_run` on a thread with a 16 MB stack, its diagnostics
captured and printed with the edge as ninja prints a command's output;
`clang++` adds `-x c++`.  A refused TU fails the edge and stops the build.
`-d spawn` runs compiles as subprocesses again.  Stockfish: 22 of 23 TUs
compile in-process, objects byte-identical to `v++ -c` as subprocesses;
`nnue/network.cpp` is refused by the C++ front end (a member named in
`decltype` inside a local class of a member function, [expr.prim.id]/3),
the same as with v++ alone, so the build stops there.  Not yet: links and
archives in-process (Stockfish's link is clang++ against libc++), the
node-count check (needs the last TU), Skia.

**Compile threads are kept** (2026-11-30).  B3 made a new thread for
every compile, so each compile made its thread-local reservations
(port/reserve.h's ranges) anew, ~125 a compile.  On Skia's src/core (232
TUs) the 16 384 ranges filled half way, and each later reservation scanned
them all with `mincore` under `vaddress_lock`: 33 s wall at -j6 (28-32 s
system, ~2.3 threads running), more with higher -j, against 7.4 s for
`v++ --batch`.  With the worker threads reused: 7.31 s at -j6, 5.57 s at
-j12, 5.35 s at -j18.  The table still fills in a process that keeps
making threads.  The slow path after it is bounded:
`vaddress_take_back` asks 16 ranges a call in turn, not all of them (a
thread-per-compile vbuild with that alone: 7.51 s).

**No other compiler is run** (2026-12-10).  A compile edge, and the prefix
probes, run `vbuild --compile` (vcc) whatever compiler the command names; a
driver's link edge runs `vbuild --link`: the Linux x86-64 line clang gives
ld, linked by vlink.  A link option the link line has no rule for fails the
edge; compile options are what vcc's driver makes of them (`-flto` is
ignored).  Not covered: a recipe the shell runs (pipes, redirections, scripts)
that itself calls a compiler.  vcc's own `v++` at -O0, 59 TUs and the link
with clang's commands, -j8, 16 cores under load: vbuild 3.3 s, ninja + clang
5.5-7.8 s.

### B4: the scheduler
The user's direction (2026-11-30): vbuild schedules everything itself.  It
detects the machine (cores and SMT siblings, caches, memory, the cgroup's
CPU and memory limits, the storage) and the build, decides how many CPU
threads and I/O threads to run, and dispatches so that the machine is used
fully and the build is parallel as far as its graph allows.  Designed in:
- **The machine, measured at start:** online CPUs and the cgroup's
  `cpu.max` and `cpuset` (a container or `systemd-run` scope may allow
  fewer), physical cores against SMT threads (a compile thread on each
  sibling of a core runs at well under twice one), L3 size (the units'
  hot set), `MemoryMax` of the cgroup or physical memory, and whether the
  files are on a page-cached tmpfs or a disk (the I/O threads' number).
  `-j` and the memory budget become caps on what is detected, not the
  plan.
- **Work as tasks, not processes:** one pool of CPU threads (one per core
  first, siblings when the measured gain says so) runs tasks: a TU's
  preprocessing and parsing, its analysis, its code generation per
  function batch, a link's stages; a few I/O threads read sources and
  headers ahead (mmap and readahead of the files a TU's depfile from the
  last run, or its header units, will want), write objects and depfiles,
  and stat for dirtiness.  Subprocess edges (code generators, scripts) get
  a CPU slot each while they run.
- **Order:** critical path first (durations from the log); among ready
  TUs, the ones that make header units others need (the first TU of each
  header set records, the rest replay: start one TU per set first, then
  fan out); TUs that share units close together while those units are hot.
- **Admission by memory:** each task's expected peak (the log's) against
  the budget; the units' cache counted too, and evicted by remaining reuse.
- **No serialization:** shared caches read without a lock (published
  once, immutable after), so wall time follows CPU time.  Today with 6
  threads on Skia the units' one mutex makes wall time worse
  (the header-units exploration, Skia).
- **Measured, not assumed:** every run reports CPU utilization over time
  (busy threads per interval), the critical path against the wall time, and
  idle time by cause (waiting for a dependency, for memory, for I/O); the
  scheduler's decisions are tested against those numbers on Stockfish,
  Skia and V8 at several CPU and memory limits (`systemd-run --user --scope
  -p CPUQuota= -p MemoryMax=8G`).

This machine: AMD Ryzen 7 9700X, 8 cores / 16 threads, 32 MB L3, one NUMA
node, 59 GB.

Cost and memory admission, critical path, locality; the memory report every
run.
**Validation:** cold build time vs `ninja` + clang on Stockfish and Skia
(the headline); peak memory within the budget given.  **Status:** not
started.

### B5: shared state across TUs, and compile-to-link pipelining
The user chose real header units (2026-11-30) over PLAN-cxx-snapshot's
prefix fork: each header analysed once per build and composed into each TU
that includes it, keeping the TU's own include structure; the plan is
The header-units exploration (HU0-HU7, decisions D1-D4 open).  Within a cold
build, where a unit's header list must be learned, the first TU of each key
compiles normally and its dependencies say what the others can share.
Header units and instantiations shared within a run under B0's keys;
links that start as objects arrive; objects written only when needed.
**Validation:** outputs byte-identical to B3's; cold time and memory reported
against B4.  **Status:** not started.

**Shared prefix (prototype, 2026-12-01).**  C++ compiles with the same
options fork from one process (`vbuild --prefix-server`, the compiler as a
library, forking at `Environment::cxx_boundary`) that has analysed
the project headers at least 10 of their sources reach by `#include` lines
(first taken from the last build's dependency log)
(`bin/vbuild/prefix.cpp`; a first build has no log and no prefix).  Off
unless asked for with `--shared-prefix` (2026-12-10; the measurements below
call the other way `--no-prefix`).  A compile the batch cannot do runs its own command.  Skia
libskia, -j16, 16 logical cores, shared machine:

| | wall | CPU | peak PSS |
|---|---|---|---|
| threads (`--no-prefix`) | 15.1-15.2 s | 188 s | 2.8-2.9 GB |
| a process per file (`--no-prefix -d spawn`) | 14.4-14.7 s | 208 s | 1.7-1.8 GB |
| shared prefix | 6.9-8.8 s | 74-81 s | 1.3-1.5 GB |

(with the 4 MB region limit).  Global definitions equal the build without a
prefix; the objects were not linked or run.  Open: the batch runs before
other edges, one group at a time; one command per file is not reported with
its time or memory; the prefix files stay in the build directory.

**QA against ninja** (`src/scripts/vbuild-test.py`, 2026-12-01).  Fixed: a macro a
source defines before an include did not reach a shared header (such a source
now compiles without the prefix: 58 of Skia's 529, where a name the shared
headers mention is defined first); every compile depended on every shared
header (the depfile now keeps those the source's own includes reach, read
textually, `scan.cpp`); `-t clean` was missing.  Skia then: 81 of 529 without
the prefix, 10-13 s on a loaded machine, a rebuild's dependencies within one
object of a normal build's for the headers sampled.  Missing includes: **a source may use
the prefix only if it last compiled without one and neither its text nor the
`#include`/`#define` lines it reaches have changed** (`.vbuild-verified`);
so a first build has no prefix, and an edited file compiles alone once.  Not
covered: a header whose body starts to use something it does not include.
Skia (loaded machine): first build 14 s, the build that chooses the headers
11 s (each candidate header compiled alone, in parallel; 55 s by search), rebuilds 6.6-7.1 s against 14 s with `--no-prefix`.

A macro a *header* defines now excludes a source only if it outlives the
header and a shared header included after it tests it in a condition or
expands it in its own code (not in another macro's body).  Skia: 488 of 529
compiles in the batch (448 before), rebuild 5.5-5.7 s, user CPU 42 s (56).

No names or paths are built in: which macros the compiler's headers react
to is read from them, the compiler listing what the sources' system includes
pull in (`-M`, kept in `.vbuild-prefix-*.compiler-headers`).

**One mode** (2026-12-01).  Compiles in threads of vbuild's process (B3),
`-d spawn` and `--no-prefix` are gone: a compile forks from its group's
prefix or runs its command.  The rows above that name those options are the
measurements that led here.

**Skia cold build, 2026-12-21** (libskia, 503 files, `--shared-prefix -j 6`
on six cores of a loaded machine).  After a regression in which 479 of 496
files lost the prefix (the members' identifier table) was fixed, and the
work on whole-table scans, copies of shared entities, the partial
specialization check and the prefix's check: 6.1-6.5 s wall, about 32 s of
CPU, 24 files without the prefix (17 define macros the prefix must not see).
ninja with clang 23 in the same session: 50 s wall, 295 CPU s at its lowest
load.  Perfect use of the six cores would take about 5.3 s; what is left is
the prefix's one-threaded analysis, the address space's lock shared by the
member threads, and other load.  Forked members tied with threads at load 6
and won at load 8-18, but a fork of the threaded process deadlocked.

### B6: OpenTTD and V8
CMake's manifest for OpenTTD (`dyndep` if modules appear), then V8 once the
C++ front end compiles it.  **Status:** not started.

### Later steps (not planned in detail)
Reuse across runs (the store kept between builds, measured apart from the
cold number); a persistent daemon; incremental linking; in-place replacement;
a shared store between machines.

## The prototype (2026-11-30)

`make -C src vbuild` builds `build/linux/src/vbuild` (hosted C++20 with the
standard library, apart from the `vcc` target until B3 links it to the
compiler): `manifest.cpp` the reader, `build.cpp` the log, classification
and executor, `main.cpp` ninja's command line.  `-d report=FILE` writes
each edge's kind, wall and CPU time and peak RSS (`wait4`).

**B3 first numbers (Stockfish, `-j 6`, cold, -k 0; vcc's runs leave out
network.cpp and the link):** in-process vcc 1.30 s wall, vbuild's peak
1.2 GB (six compiles at once); `v++ -c` as subprocesses 1.27 s; ninja +
clang (all 23 TUs and the link) 2.96 s.  In-process alone wins nothing yet,
as expected: process start is not where the time goes; what it gives is
the place where B5 shares header units between the jobs.

## Measuring what TUs share: `src/scripts/build/tu-overlap.py`

Each TU is preprocessed with `-E -dD` (clang, or `--pp v++`): the output
has every token the parser sees, every `#define`/`#undef` in order and the
line markers of each `#include`, so two TUs whose outputs agree up to a
point are two compilers in the same state at that point.  The flags that
change parsing or code but not the text (`-O`, `-f`, `-m`, `-std`) head the
stream, and the main file's name is one name for all TUs (it only reaches
`__FILE__` and diagnostics).  Work is counted in tokens.  Per TU:

| Measure | What | Sharing |
|---|---|---|
| prefix | the longest prefix equal to another TU's | **certain**: a snapshot after it is the state the TU needs |
| instance | an `#include` whose whole expansion (macros too) another TU had, past the prefix | **possible**: same text, other context; needs a check that the header does not depend on what came before |
| file | lines of a header another TU included with other text (guards, macros) | **wrong**: what a cache by file name would share |
| unique | the rest | none |

`--pair A B` shows where two TUs diverge; `--causes N` the most common
divergence points (what breaks sharing, by place); `--sample N`/`--match`
for big builds.

## Measurements

**Stockfish, ninja + clang -O2, cold, `-j 6` (2026-11-30):** 2.96 s,
largest job 210 MB (`search.o`, 1.3 s).  vbuild running the same edges as
subprocesses: 2.99 s, same binary.

**Overlap (tokens of `-E -dD`, clang's preprocessor):**

| | TUs | tokens | prefix (certain) | instance (possible) | file (wrong) | unique |
|---|---|---|---|---|---|---|
| Stockfish | 23 | 13.0 M | 0.4% | 72.7% | 21.2% | 5.8% |
| V8 (60 TUs sampled from `src/`) | 60 | 121.5 M | 17.9% | 64.3% | 13.6% | 4.2% |

**Which of the "possible" share is certain: header units (`--units`).**
A shared header instance is counted certain when it behaves as a header
unit in the TU: `#include "H"` alone, with the TU's options, parses; and
the TU's expansion of H is that standalone expansion less nested headers
the TU had already (left out whole by include guards or `#pragma once`;
system-header flags ignored); and the `#include` is at file scope (brace
depth 0).  A header that fails is looked into, up to four levels, for
nested headers that pass.  (A first attempt, "does the TU's text of H parse
alone", was the wrong test: it fails for nearly every header, because the
guards removed what another header had brought in before; `size_t`,
`is_integral`, `allocator` led its list.)

| | header units | of "possible" | certain in all (prefix + units) | work if shared | distinct units used by 2+ TUs |
|---|---|---|---|---|---|
| Stockfish | 66.8% | 91.9% | 67.1% | 3.04x less | 503 |
| V8 (60 TUs) | 54.5% (at least) | 84.7% | 72.4% | 3.63x less | 2061 |

The V8 run (10 min, 46 CPU-min) had a bug since fixed (a relative header
name looked up next to the temporary file: ~1.4 M tokens rejected as "file
not found"), so its numbers are a lower bound.  What is left over, by
reason (V8): the TU expands the header otherwise (macros defined before
it, or a different order of nested headers: 8.0 M tokens, 6.6%), headers
that may only be included from another (glibc's `bits/*.h`: they say so
with `#error`), and `#include` inside a namespace or `extern "C"` block
(0.15 M).

What it says:
- **Prefix sharing alone (vccd's prefix snapshots) is nearly worthless for
  C++ projects that include their own header first** (Stockfish: every TU
  diverges at `foo.h`); V8 gets 1.22x from it.
- **Header units are the unit of sharing: two thirds or more of all
  preprocessing and parsing, 3x to 3.6x less work, with certainty** in the
  sense above.  They need a compiler that keeps one parsed state per
  (header, options) and merges what two units both declare, as clang's
  modules do; the plan's shared state (B5) is that, not prefix snapshots.
- "Certain" here is about text and parsing alone.  What remains is the
  difference between `#include` and `import` in C++ itself: a declaration
  the TU makes before the `#include` can still change what the header's
  code means (an overload that wins a call in a non-template function, a
  specialization that comes first).  B5 must detect that (an earlier TU
  declaration the unit's lookups would have seen) or verify it (compare
  the unit's results with the TU's own parse while it is being built up).
- Next measurements: why "expands otherwise" (which macros, which
  headers), and the memory of one parsed state per unit (2061 units in 60
  V8 TUs).

**Manifests read by vbuild (`-t classify all`):**

| | compile | link | archive | tool | shell |
|---|---|---|---|---|---|
| Stockfish (generated) | 23 | 1 | | | |
| OpenTTD (CMake) | 525 | 3 | | 48 | 313 |
| V8 (GN, `out/clang`) | 4316 | 43 | | 25 | 115 |

OpenTTD's shell edges are mostly its language files (`cd DIR && cmake -E
... && strgen ...`) and CMake's own steps; V8's are torque, code
generators and `gn` itself.

## Harness and CI
`src/scripts/build/`: cold build of a project by `ninja` + clang and by vbuild,
times and peak memory, output comparison; a fast test of manifests and edge
cases that needs only the checkout goes into `src/ci-tests.cmake` (B2).  The
project builds need `work/` and stay local.

## Risks
- **The C++ front end gates everything after Stockfish:** with no fallback, a
  project is a target only when vcc compiles every TU.
- **Clang command lines in CMake/GN projects** carry flags vcc does not
  support; each is a refusal until handled.
- **Ninja's semantics are subtle** (restat, regeneration, order-only
  dependencies, depfile timing); B2 must match them before speed work starts.
- **Shared state must not change output:** every step that shares or reuses
  is checked byte for byte against the step before it.
- **Memory at Chromium scale** is an extrapolation until B0's V8 numbers exist.

## Prior art
- Ninja (the manifest format and its semantics), samurai and n2 (Ninja
  reimplementations), siso and reclient (Chromium's Ninja-compatible remote
  builders).
- Bazel/Buck2 (content-addressed actions, remote execution), ccache/sccache
  (output caching keyed by inputs).
- zapcc (a clang compile server caching headers and instantiations), clang
  modules and PCH.
- mold and lld (parallel linking), MSVC `/INCREMENTAL` and Zig's incremental
  linker, Live++ and Edit and Continue (hot reload).
- vccd (this repository): the kernel build in one server.
