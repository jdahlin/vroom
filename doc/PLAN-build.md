# vbuild: a Ninja replacement that knows it is compiling

Open steps with an issue: [#2101](https://github.com/jdahlin/vroom/issues/2101), [#2102](https://github.com/jdahlin/vroom/issues/2102), [#2200](https://github.com/jdahlin/vroom/issues/2200), [#2201](https://github.com/jdahlin/vroom/issues/2201).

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
of `-j`, and overlap phases Ninja keeps apart.


## State (2026-12-24)

A prototype, `src/bin/vbuild/`; without a registered test.

- **Works:** reading `build.ninja`, dirtiness and restat, compiles, archives and links in-process.
- **Gone (2026-12-25):** the shared prefix (`--shared-prefix`: files with the same options forked from one process that
  had analysed the headers they share) was built on the first C++ analysis and went with it ([PLAN-cxx-prefix.md](PLAN-cxx-prefix.md)).
  With it Skia's library, 503 files on six cores of a loaded machine (2026-12-21), took 6.1-6.5 s and about 32 s of CPU;
  ninja with clang 23 in the same session 50 s and 295 s of CPU.
- **Open:** the scheduler (B4), links that start while objects arrive (B5), a store between builds, incremental links.

Real projects are built through `packages/` (vcpkg), not by project scripts.

## Decisions (interview with the user, 2026-11-30)

| Question | Decision |
|---|---|
| TUs vcc refuses | **Failure: the build stops.**  No clang fallback.  A project is a target once vcc compiles all of it. |
| Baseline | **`ninja` + clang** (what users have today), same build.ninja, same flags. |
| Ninja's feature set | The user is not attached to Ninja's architecture: read its input, then decide per construct how to map it to fast compilation.  Do not copy Ninja's internals. |
| Non-compile edges | Depends on what they run: commands that run often are **implemented inline**.  A **shell-parsing mode inside vbuild** for recipe command lines is acceptable; anything it cannot handle goes to `/bin/sh -c`. |
| Interface | **Drop-in `ninja` binary**: same command line and output, so `CMAKE_MAKE_PROGRAM`, GN and Meson point at it unchanged. |
| Program and daemon | **A new program, `vbuild`** (also run as `ninja` through argv[0]).  It links the compiler, assembler, linker and archiver as libraries.  **In-process first:** the whole build runs in the `vbuild` process; a persistent daemon comes only when cross-run caches need one. |
| Store | **Per build directory** (`.vbuild/` beside `build.ninja`), content-addressed, mmap'd.  Deleting the build directory forgets everything. |
| Remote store / execution | **Not now, keep open:** keys and formats are machine-independent (no absolute paths or inode numbers in a key). |
| Debug information | **Whatever the flags say:** output as clang's for the same flags, no forced split DWARF. |
| Scheduler | **vbuild gets its own scheduler** . |
| Cold build | **True cold: an empty store** and an empty build directory.  Reuse across runs is measured separately in a later step. |
| Incremental link and hot reload | **Later; focus on cold first.**  Platform to be decided then. |
| First gate | **Cold build time** vs `ninja` + clang, and a **peak memory report** (per TU, per shared cache, whole process) on every run. |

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

### What a prefix changes for a TU

| # | difference | Stockfish, system prefix | in general | detectable |
|---|---|---|---|---|
| 1 | Declarations and macros of headers the TU never included are visible: an ill-formed TU (a missing `#include`) is accepted; a name can resolve differently (an overload of another header is a better match; `abs` with only `<cstdlib>`); a global of the TU can clash with a C library name | 23 of 23 accepted, same defined symbols and sizes, both compilers; json 71 of 71 | [res.on.headers]/1 lets a C++ header include any other, so a portable program cannot rely on a standard name being absent; this implementation's behaviour can still change | yes: record for each name, overload, specialization and macro the TU's own text uses which file declares it, and compare with the files the TU's own includes reach |
| 2 | Order: the prefix's headers come before all of the TU's text, in the prefix's order.  A macro the TU defines before an include (`_GNU_SOURCE`, `NOMINMAX`) no longer reaches the header | no difference seen | common in C-style code | yes: a macro the TU defines or undefines whose name the prefix's text spells, before a TU include of a prefix file |
| 3 | An include inside a scope (`extern "C" {`, `namespace`) or with a pragma open (`pack`, `visibility`) | none | rare | yes: the include is not at the top level, or pragma state is not the default |
| 4 | Order of entities: labels (`.L.str.N`), order of functions in the object, `__COUNTER__` values | v++ 18 of 23 objects differ in bytes, clang 5 | always | not a change of meaning; it rules out "byte-identical to the build without a prefix" as the test |
| 5 | Things a header makes every TU emit: a namespace-scope variable with a dynamic initializer, `__attribute__((constructor))`, an explicit instantiation definition, file-scope `asm` | none in libc++ 23's headers; project headers: `SYSTEM_THREADS_NB` appears in 14 TUs that do not include numa.h | changes static initialization of TUs | yes: list them when the prefix is built; filter by the TU's reach, or refuse the header as a prefix member |
| 6 | TU-wide facts set by the prefix: v++'s personality reference in two objects | 8 bytes and an undefined symbol | | fix in lowering: set it when a function that needs it is emitted |
| 7 | Inlining and overload decisions inside the TU's own functions: `UCIEngine::move` changed size on prefix2.h | not on the system prefix | project headers | not investigated |
| 8 | `-MD`: every file of the prefix is a dependency of every TU | 23 depfiles list all files | a superset is safe for a build system, and equals clang's with `-include` | |
| 9 | `-H`, `-dM`, `-dD`, the `-fcxx-dump=` outputs | | | prefix mode is off for them |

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
