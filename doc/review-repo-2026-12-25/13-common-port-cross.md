# common/ + port/ + host-* and the cross-module view — review notes

Tree: commit 1a884b98a4, paths relative to `src/` unless they start with `doc/` or `TODO.md`.
Counts are from `rg` over `*.cpp, *.h, *.inc`, excluding `test/`, `third_party/`, `headers/`,
`runtime/` and (unless said) `bin/vtest/`; they are approximate by a few per cent.

## Coverage

Read in full (this pass): `port/task.cpp` (491), `port/reserve.cpp` (436), `port/job-regions.cpp` (111),
`port/fault.cpp` (212), `common/intern.cpp` (354), `common/fail.cpp` (79);
`include/common/{fail,hash,string-index,indexed-table,vector,region,scoped-cleanup,scratch,buffer,intern}.h`,
`include/port/{task,job-regions,file,tree}.h`, `include/host-posix/host/file.h` (400),
`bin/vtest/check-std-headers.cpp`.

Sampled: `include/common/text-buffer.h` (first 110 of 179), `string-table.h` (head), `leb128.h`/`bytes.h`/
`format.h`/`checked-arithmetic.h` (signatures and users), `include/port/{sync,fd}.h` (outline),
`include/host-posix/host/threads.h` (head), `include/host-windows/host/file.h` (lines 395-470),
`driver/job.cpp` 1195-1275, `driver/searchpath.cpp` 108-345, `codegen/unit-emit.cpp` 1-130, 300-330, 760-900,
`codegen/prepass.cpp` 700-830, `ld/region.cpp` 25-110, `ld/thread-pool.cpp`, `bin/v++/v++.cpp` 85-125, and the
hit lines of every cross-module grep below (each "worst" site was opened).

Not read: `include/common/{softfloat (1018), bigint, constant-arithmetic, digest, archive-reader, response-files,
cmdlib, dwarf, span, literal, int128, startup, asan}.h`, `common/{constant-arithmetic, digest-*, archive-reader,
response-files}.cpp`, `port/{crc32c, page-snapshot, msvc-toolchain, stack-guard, pure-virtual}.cpp`,
`port/darwin`, `port/windows`, `include/port/{thread, memory, fd (classes), process, path, glob, module, cpu,
resources, clock, x86native*}.h`, the rest of `host-posix` (process, stack, memory, cpus, performance-counters)
and nearly all of `host-windows` (2648 lines).  The earlier reviewer's file lists many of these as read but
recorded no finding from them; treat them as unreviewed.

## State of the module

`common/` and `port/` themselves are small (about 12k lines), consistently written and well commented: one
failure path, regions over lazily mapped reservations, one thread pool with a CPU budget, a host layer chosen by
include path.  Two things are wrong with the picture.  First, the failure path is a `longjmp` with no cleanup
registry, and the code around it assumes single-threaded, one-shot processes: a failure inside a parallel loop,
under a lock, or while region sets are taken leaves process-wide state broken, which matters exactly in the
long-lived modes (`v++ --batch`, vbuild's in-process compiles and links).  Second, the rest of the tree mostly
does not use the library: `port/` is respected (threads, mmap, clocks and file calls are almost all behind it),
but `common/`'s containers are not.  There are about 60 private open-addressing hash tables, about 95 hand-written
`realloc` growth sites and five private growth macros, seven arena allocators and five byte-buffer types outside
`common/`, while `common/string-index.h` has four user files, `port::file_write_all` has none and
`common/format.h` has none.  The C++ front end built its own container family (`OwnedArray`, `StableArray`,
`OwnedBuffer`, `OwnedString`, sema2's `IndexMap`/`IndexSet`/`Table`) in `include/frontend/cplusplus/`, and Rust
reuses that one, so the tree has two container libraries, and the newer, typed one is not the shared one.

## DUPLICATION

### [high] [CONFIRMED] About 60 private open-addressing hash tables in 49 files; common/ has no integer-keyed map
`common/` offers only `string-index.h` (string to index; used by `frontend/c/ast-builder.cpp`,
`frontend/rust/unit.cpp`, `ld/dynamic-executable.cpp`, `platform/darwin/macho-linker.cpp`) and the identifier
table.  Every other table is written out with its own hash, probe loop and growth, found by the probe pattern
`x = (x + 1) & mask`:

| module | files with a private table | examples (file:line of the probe) |
|---|---|---|
| frontend/cplusplus/sema | 7 | `template/member-definition.cpp:652`, `template/template-argument.cpp:267,290`, `exception/noexcept-specifier.cpp:381`, `declaration/declarator-meaning.cpp:430,455`, `entities.cpp:64,145,156`, `template/variadic-template.cpp:67,75`, `types.cpp:89,103,108` |
| frontend/cplusplus/sema2 | 6 | `storage/type-interner.h:50,193`, `storage/name-index.h:32,55,91`, `model/index-map.h:70`, `model/index-set.h:65`, `storage/wide-constants.h:23,55`, `storage/specialization-keys.cpp:66` |
| ld (+ arch/a64/ld) | 9 | `lazy-archive.cpp:41,51`, `global-symbols.cpp:62,97`, `dso.cpp:54,62,78`, `symbol-resolution.cpp:76,86`, `section-placement.cpp:45,62`, `string-merge.cpp:129,162`, `relocatable-link.cpp:35`, `objcopy.cpp:278,317,345`, `arch/a64/ld/thunk-model.cpp:51,68` |
| vir | 5 | `vir.cpp:161`, `parse.cpp:95,100,119`, `interpret.cpp:398,419,434`, `pass/simplify/rules.cpp:55`, `pass/simplify/value-numbering.cpp:25` |
| frontend/pp | 5 | `macro.cpp:66`, `header-cache-store.cpp:77`, `header-cache-key.cpp:137`, `include.cpp:425,471`, `translation-unit.cpp:435` |
| frontend/c | 4 (about 9 tables) | `replay.cpp:684,959,998,1329,1385,2487`, `type.cpp:173,417`, `ast-builder.cpp:108,152,1208`, `object-representation.cpp:354,382,392` |
| codegen | 3 | `vir/lower-memory.cpp:1119,1125`, `vir/variables.cpp:79,90`, `opt/tail-borrow.cpp:497` |
| C++ lexer / parser | 3 | `lexer/identifiers.cpp:35,40`, `lexer/keyword.cpp:103,210,228`, `parser/declared-names.cpp:168` |
| as, obj, arch/a64/as | 3 | `as/symbol.cpp:65,94`, `obj/obj.cpp:151,164`, `arch/a64/as/enc.cpp:84,94,838,847` |
| platform/win, driver, rust | 3 | `platform/win/pe-input.cpp:1328,1339`, `driver/cmdline.cpp:1501,1512`, `frontend/rust/names.cpp:27` (chained) |

Harm: each has its own load factor, growth and out-of-memory handling (several check nothing), none is tested
alone, and a fix to one (for example the probe-length or tombstone rules) never reaches the others.
Smallest fix, and the headline: move sema2's `IndexMap<Value>` and `IndexSet<I>` (`model/index-map.h:20`,
`model/index-set.h:18`: 64-bit key or pair of 32-bit keys, open addressing, no deletion) into
`include/common/` as the one integer-keyed map and set.  That single facility covers about 40 of the 60 (every
table keyed by an id, an index pair or a pointer: all of sema1's seven, sema2's, vir's value and constant tables,
codegen's three, ld's thunk/section maps, C's type and replay tables); the string-keyed ones in ld, as, obj and
pe-input go to `string-index.h`, which already exists.

### [high] [CONFIRMED] The mixing constant is copied with the tables: about 75 hand-written hash functions
`0x9e3779b97f4a7c15`, `0xff51afd7ed558ccd`, FNV-1a (`2166136261`/`16777619`, `0xcbf29ce484222325`/`0x100000001b3`)
and `* 31`/`* 33`/`* 131` appear at about 75 sites outside `common/`: pp 12 (7 files), sema1 12 (6), vir 12 (5),
sema2 9 (6), C 7 (2), arch/a64 5, codegen 4, C++ lexer 3, rust 2, driver 2, ld 2.  Four separate FNV-1a string
hashes: `arch/a64/as/enc.cpp:68`, `driver/cmdline.cpp:1485`, `frontend/cplusplus/lexer/keyword.cpp:84`,
`vir/parse.cpp:65` (plus `frontend/c/replay.cpp:889`, `frontend/pp/translation-unit.cpp:424`), while
`common/hash.h` offers `hash_bytes`/`hash_string` (9 includers).  Three copies of the same
"two words through two multipliers" mixer: `vir/vir.cpp:131-135`, `vir/pass/simplify/rules.cpp:49-51`,
`vir/pass/simplify/value-numbering.cpp:16-23`.  Smallest fix: add `hash_u64(uint64_t)` and
`hash_combine(uint64_t, uint64_t)` to `common/hash.h`; the map above takes its hash from there.

### [high] [CONFIRMED] About 95 hand-written realloc growth sites and five private growth macros beside vector.h
Raw `realloc(` outside `common/` and vtest: codegen 30 (13 files), arch/a64 17 (one file), C 13, vir 11, ld 7,
platform/darwin 7, pp 3.  `VVECTOR_*`/`vector_reserve` users: ld 87 uses in 22 files, then arch/a64 19, x64 10,
codegen 9, win 6, vir 2, pp 1; the C and C++ front ends, vir and codegen essentially do not use it.
Private copies of `VVECTOR_APPEND`: `vir/vir.cpp:1200` (`VIR_UNIT_GROW`), `vir/parse.cpp:30`
(`VIR_PARSE_VECTOR_PUSH`), `codegen/vir/builder.h:195` (`VIRBUILD_ARRAY_GROW`), `frontend/c/replay.cpp:47,57`
(`VGROW`, `VGROW_SIZE`), `platform/darwin/macho-linker.cpp:231` (`MACHO_VECTOR_GROW`); private growth functions:
`arch/a64/codegen/opt.cpp:623` (`grow_to`), `codegen/rec/slots.cpp:18`, `frontend/c/replay.cpp:1472`.
Worst sites: `codegen/debug-frame.cpp:27,177,396,428,461,480` (the same seven lines six times),
`codegen/debug-unit.cpp:463,680,1078,1372,1390`, `arch/a64/codegen/opt.cpp:346-378` (14 parallel arrays grown by
14 reallocs), `codegen/vir/debug-values.cpp:41,157,164,196`.
Growable array types defined outside `common/`: `codegen::Array` (`include/codegen/gen.h:29`),
`OwnedArray`/`StableArray` (`include/frontend/cplusplus/owned.h:261`, `stable-array.h:42`), `pp::EmbedList`
(`frontend/pp/embed.cpp:36`), `rust::List`/`Pool` (`frontend/rust/syntax.h:48,70`), sema2 `Table`
(`sema2/storage/table.h:14`), `sema2/lower/vectors.h:58`.
Smallest fix: `common::Vector<T>` already exists as a type (`vector.h:132`) but has only begin/end; give it
`push`/`reserve` members over `vector_reserve` and replace the five macros first (one PR each, lines go down).

### [medium] [CONFIRMED] Five byte/text buffer types and seven bump allocators
Buffers: `common::Buffer` (`buffer.h:57`, about 1300 uses in diag, C++ dump/abi/emit, vir), `common::Tbuf`
(`text-buffer.h`, codegen), `OwnedBuffer`/`OwnedString` (`include/frontend/cplusplus/owned.h:799,976`),
`driver::Buffer` (`driver/driver-internal.h:38`), `MachoBuffer` (`platform/darwin/macho-linker.cpp:1011`), plus
ad hoc ones (`platform/darwin/apple-dialect-translate.cpp:29`, `frontend/pp/macro-dump.cpp:27`,
`vir/parse.cpp:318`, `bin/vasm/vasm.cpp:130`).
Arenas: `common::Region` (as, obj, pp), `ld::region_alloc` (`ld/region.cpp:77`, its own block chain and lock),
`PeArenaBlock` (`platform/win/pe-linker.cpp:79`), `macho_alloc` (`platform/darwin/macho-linker.cpp:216`),
`lex::region_allocate` (`frontend/lex/lex.cpp:1918`), `vir::unit_alloc` (`vir/vir.cpp:1163`, a malloc per
object remembered in a list), `rust::Pool` (`frontend/rust/syntax.h:70`), and `StableArray` over job regions.
Fix: none urgent; the two linkers' arenas (`ld`, `pe`) are the same thing and the PE one is the weaker copy.

### [medium] [CONFIRMED] `port::file_write_all` has no caller; six private write-all loops, three behaviours
`include/port/file.h:163` loops over short writes and retries `EINTR`.  Nobody calls it.  Private loops:
`driver/output.cpp:39` and `include/common/buffer.h:125` (same as file_write_all), `ld/output-file-write.cpp:104`,
`platform/darwin/macho-linker.cpp:2282`, `platform/linux/elf.cpp:569`, `platform/win/pe-write.cpp:802` (these
four treat `EINTR` as a write error).  Single unlooped writes with the result compared or dropped:
`platform/win/pe-export.cpp:641`, `driver/tokcmp.cpp:171`, `diag/report.cpp:90,167,192,221`,
`diag/render-vcc.cpp:629`, `diag/output-json.cpp:245`, `include/port/tree.h:91`.  Fix: call `file_write_all`
at all of them; `diag/report.cpp:192` (the SARIF/HTML file) then reports a short write instead of leaving a
truncated file.

### [medium] [CONFIRMED] LEB128, byte loads and hex digits written again beside leb128.h, bytes.h, format.h
`common/leb128.h` is used by `as/` (43 uses), `ld` (5) and `platform/win` (1).  Private encoders:
`as/as-internal.h:485,493`, `platform/win/coff.cpp:635` (`coff_uleb`), `platform/linux/elf.cpp:263`,
`codegen/debug-unit.cpp:1456` (a `sleb` lambda) and length loops at `:333,346,368`,
`arch/x64/codegen/print.cpp:318`.  `common/bytes.h` (`vbytes_load_u32`...) has 17 uses; private loaders:
`include/platform/win/coff-format.h:174-200` (`pe_rd16/32/64`, `pe_wr16/32/64`),
`arch/a64/obj/fixup.cpp:33` (`get32`), `platform/win/pe-input.cpp:1124`, `pe-export.cpp:354`,
`frontend/cplusplus/emit/ms-exceptions.cpp:15`.  `common/format.h` (`format_unsigned`, `format_hex`,
`vhex_digit_value`) is included by two headers and called by nobody, while five private hex-digit functions
exist: `as/as-internal.h:335`, `arch/a64/codegen/obj.cpp:682`, `vir/parse.cpp:295`, `frontend/lex/lex.cpp:752`,
`frontend/cplusplus/lexer/character-literal.cpp:29`.  `as/dwarf-line-table.cpp:730` has a private MD5 although
digests live in `common/digest.h`.  Fix: delete `format.h` or use it; route the LEB and byte helpers to common.

### [low] [CONFIRMED] Overflow checks: `checked-arithmetic.h` used by vir, ld, rust; front ends call the builtin
`checked_add/multiply/range`: 34 uses (vir 11, ld 7, rust 3).  Direct `__builtin_*_overflow`: pp 18,
C++ parser 6, `frontend/cplusplus/ext` 6, sema1 5, C 3.  Same operation, two spellings; low harm.

### [low] [CONFIRMED] host-posix and host-windows share almost no text, as designed
The two host directories are parallel implementations with thin inline wrappers (1626 and 2648 lines); the
shared-line count per header pair is under 15.  The one real duplicate is `elf.h`: `include/host-darwin/elf.h`
(125 lines) and `include/host-windows/elf.h` (115 lines) are near copies of each other; one file under
`include/host-vcc/` would do.

## ARCHITECTURE

Largest files of the module (no god files here):

| file | lines |
|---|---|
| `include/common/softfloat.h` | 1018 |
| `include/port/x86native-data.inc` | 891 |
| `include/host-windows/host/file.h` | 497 |
| `port/task.cpp` | 491 |
| `port/reserve.cpp` | 436 |
| `include/host-windows/host/int128.h` | 428 |
| `include/host-posix/host/file.h` | 400 |
| `common/intern.cpp` | 354 |

Largest functions: `task_parallel_for` (`port/task.cpp:308`, 92 lines), `job_region_debug_release`
(`port/job-regions.cpp:49`, 60), `vaddress_grow` (`port/reserve.cpp:174`, 60).

### [high] [CONFIRMED] Two container libraries; the shared one is the older, untyped one
`include/common/` holds the C-style macros and structs (`VVECTOR`, `Buffer`, `StringIndex`);
`include/frontend/cplusplus/{owned,stable-array,enum-array,table-index}.h` hold the typed, bounds-checked
family, and `frontend/rust` uses that one (324 `OwnedArray` uses in 37 files).  A module outside the C++ front
end that wants a typed array must include a C++-front-end header (Rust does) or write its own
(`codegen::Array`, `include/codegen/gen.h:29`).  Wrong owner: the generic containers belong in
`include/common/`, with `owned.h` keeping only what is front-end specific.  This is the precondition for the
DUPLICATION fixes above.

### [medium] [CONFIRMED] vbuild is exempt from the std-header rule on purpose, and schedules with three thread APIs
`bin/vtest/check-std-headers.cpp:27-30` exempts `src/test/`, `src/headers/`, `src/runtime/`,
`src/tools/clang-builtins/`, `src/bin/vbuild/` and `src/bin/virprove/` (comment: "the host-only tools that link
clang or Alive2, and vbuild").  The allowlist there is 15 headers (`optional`, `source_location`, `ranges`,
`string_view` added to the 11 in `AGENTS.md`; `<variant>` is not on it).  No file outside the exempt
directories includes a banned header.  vbuild (4319 lines) uses `std::string` 484 times, `std::vector` 146,
`std::set` 22, `std::mutex` 19, `std::unordered_set` 14, `std::unordered_map` 11, `std::thread` 8.  It is not a
host-only tool like the other two: it calls `driver::job_run` and `ld::ld_main` in-process
(`bin/vbuild/server.cpp:30`, `prefix.cpp:78,546,621`, `link.cpp:315`), on `std::thread`
(`build.cpp:591,653,694`, `prefix.cpp:175,379`), on `port::thread_start` (`prefix.cpp:634`) and with
`port::task_budget_set` (`build.cpp:1115`); it spawns with raw `posix_spawn`/`pipe2` (`build.cpp:710-752`)
beside `port/process.h`.  Harm: compile jobs run on threads the pool does not count, so the "one budget" of
`port/task.h` is exceeded by vbuild's own threads times each job's helpers; and the exemption hides that the
long-lived process the OWNERSHIP findings matter most for is the one outside the rules.  Smallest fix: run
vbuild's jobs through `task_spawn` (which today has no caller, see below) and narrow the exemption to the
manifest parser.

### [medium] [CONFIRMED] Dead API in port/task: `task_spawn`, `task_wait_idle`, the blocking regions
No caller outside tests for `task_spawn`/`task_wait_idle` (`port/task.cpp:403,433`);
`task_blocking_begin/end` are reached only through `task_mutex_lock` (`ld/link-entry.cpp:25`,
`platform/darwin/macho-linker.cpp:537`, `platform/win/pe-linker.cpp:320`).  About 90 lines (job queue, idle
condition, `blocked` accounting) written for the removed vccd server.  Either vbuild uses them or they go.

### [medium] [CONFIRMED] 45 environment variables read by `getenv` outside vtest; one selects optimizations
`getenv(` per module: pp 10, C 10, port 7, codegen 7, driver 6, lextest 4.  `codegen/unit-emit.cpp:775-781`
reads four per translation unit, among them `VCC_NOOPT` into `unit.cleanups_disabled`, which twelve sites in
`arch/x64/codegen/{print,frame,lower}.cpp`, `arch/x64/vir/{moves,function}.cpp` and
`arch/a64/codegen/func.cpp:531,539` test: an environment variable that switches optimizations, against
`AGENTS.md` ("No environment variable selects an optimization").  In an in-process build these read the
builder's environment, not the job's (`driver::environment_get(env, ...)` exists for that).  Fix: a `-fvir-*`
developer option for `VCC_NOOPT`; the statistics switches read once at startup.

### [medium] [CONFIRMED] Failure and report paths outside fail.h
Direct `exit`/`abort` in library code: `platform/win/pe-linker.cpp:88` (`pe_oom`),
`platform/darwin/macho-linker.cpp:227,238,1023`, `diag/report.cpp:102` (fatal diagnostic with no
`fatal_jump`), `vir/register-allocation-check.cpp:666` (`abort()` on malloc failure).  Tools:
`bin/viralloc/viralloc.cpp:241,338`, `bin/vasm/vasm.cpp:25`, `bin/lextest/lextest.cpp:109`,
`bin/virtest/edit-test.cpp:41,420`, `bin/vbuild/main.cpp:231`.  `fprintf(stderr` in library code, which in an
in-process build goes to the builder's stderr and not the job's diagnostics: `codegen/vir/build-attempt.cpp`
(13), `codegen/vir/pass-table.cpp:1020,1346,1393`, `arch/x64/vir/function.cpp:656,669,684`,
`frontend/cplusplus/emit/definitions.cpp:323`, `frontend/cplusplus/parser/declaration/simple-declaration.cpp:90`,
`vir/pass/vectorize.cpp`, `vir/pass-list.cpp`.  `common::job_fail` itself writes to `job_fail_fd` and, when
that is not 2, to stderr as well (`common/fail.cpp:33-34`, "the server's log too"; there is no server now).

### [low] [CONFIRMED] AGENTS.md is stale for this module's surroundings
`bench/` does not exist (every command in "Build and test" names it; the checks moved into `bin/vtest`),
`src/server/`, `src/utils/`, `doc/PLAN-quality.md`, `doc/quality/` are gone, the std-header allowlist has 15
entries not 11, and `include/common/intern.h:6-9` still describes "2^23 slots ... inserted with a single CAS"
while `intern.cpp` grows from 2^15 to 2^24 under a mutex.

## OWNERSHIP

### [high] [CONFIRMED] A `job_fail` inside `task_parallel_for` either kills the process or leaves the loop record live on a dead stack
Settles O3 of `doc/REVIEW-repo-2026-12-25.md`.  `common::job_jb` is set in exactly one place
(`driver/job.cpp:1228,1257`), thread-local, on the job's thread.  `codegen/unit-emit.cpp:866-870` runs
`codegen_measure_slot_run` and `codegen_drain_slot_run` (the whole per-function code generation, VIR passes and
lowering) through `port::task_parallel_for`; the slots only have `e->bail_jump` for reported errors
(`unit-emit.cpp:93`).  Every `VBUG`, `VCHECK`, `common::out_of_memory`, region overflow
(`common/region.h:122`) and text-buffer overflow (`text-buffer.h:49`) below them goes to `common::job_fail`
(sites: codegen 51, vir 38, arch 25, include/common 25).
- On a helper thread `job_jb` is null, so `common/fail.cpp:37,76` call `exit(1)`/`exit(70)`: one translation
  unit's internal error ends a whole `v++ --batch` or vbuild process.  `include/port/task.h:19-20` states "an
  item run by a helper must not vjob_fail"; nothing enforces it and codegen violates it by construction.
- On the caller's slot it jumps to `driver/job.cpp` past `task_parallel_for`: the `TaskLoop l` of
  `port/task.cpp:311` stays in `open_loops` when `want > 0` (the next `dispatch_locked` hands a thread a record
  on a dead frame), helpers already in `loop_run` keep calling `l.fn(l.arg, i)` on the abandoned `ctx`/`unit`
  and then write `l->active` and signal `l->done` (`task.cpp:277-278`), and for an outside caller
  `running`/`counted` (`task.cpp:371-372`) are never given back, so the budget is one lower for the rest of the
  process.
- `ld/thread-pool.cpp:17` (every parallel linker pass) has the same shape; `bin/v++/v++.cpp:104` is safe (each
  item is a whole job with its own jump buffer).
Smallest fix: `task_parallel_for` gives each thread that runs items a jump buffer (set `job_jb` around
`loop_run` on helpers and on the caller), records the first failure in the `TaskLoop`, sets `next = n`, waits
for `active == 0`, unlinks, then re-raises on the caller's original buffer.

### [high] [CONFIRMED] No cleanup registry behind the one failure path: region sets, locks and heap blocks leak per failed job
`job_fail` is a bare `longjmp`; `driver/job.cpp:1247-1262` then closes the preprocessor and its own buffers.
Everything else a job holds is lost:
- `codegen/unit-emit.cpp:686` (`codegen_round_pool`), `:855` (`codegen_context_pool`, 17 regions per context,
  up to 64 contexts), `:498`, `:1242`: sets taken with `job_region_pool_take` are given back only on the normal
  path (`:214,551,1217,1271`).  After a failure nobody holds the pointers: the mappings (each region at least
  64 MiB of address space, `e->records` alone 2^24 records) and their resident pages are never reused, and each
  takes one of the 16384 lazy ranges of `port/reserve.cpp:104`.  The `calloc`'ed `ctx` array and the `unit`
  arrays (`unit-emit.cpp:853,877-878`) leak with them.
- The C front end solved this privately (`frontend/c/translation-unit.cpp:66-67`: a thread-local remembers the
  set and gives it back at the next take), the C++ front end by a saved binding
  (`driver/job.cpp:1220,1246`); `StableArray`'s destructor (`include/frontend/cplusplus/stable-array.h:74`) is
  skipped (the sema2 model leak, already recorded by another reviewer).
Smallest fix: one facility in `common/fail.h`, `job_at_exit(fn, arg)` on a per-thread list that the driver runs
after either `setjmp` return, and the pools register their give-back there.  It replaces three private
mechanisms and is what makes the `scoped-cleanup.h` rule ("must not call anything that can vjob_fail")
checkable instead of a comment.

### [medium] [CONFIRMED] `job_fail` is reached with process-wide mutexes held
Settles the second half of O3.
- `port/reserve.cpp:232`: the SIGSEGV handler calls `common::job_fail` (`dprintf`, `fprintf(stderr)`,
  `longjmp`) when a page cannot be mapped (address-space limit, `vm.overcommit`, map-count limit).  The fault
  is synchronous, so the hazard is what the faulting code holds: `common/intern.cpp:211` writes
  `intern_ents[id]` (a lazily mapped reservation) under `table_lock`; a failure there leaves the lock held and
  every later first-seen identifier in the process blocks for ever.  The handler is installed with
  `SA_NODEFER` and an empty mask for exactly this jump (`reserve.cpp:303-306`), so the jump itself is sound;
  the lock is the defect.  With `job_jb` null (any helper thread) the same path is `exit(1)` from a signal
  handler.
- `common/intern.cpp:176` via `grow` (`table_new` -> `out_of_memory`) under `table_lock`.
- `port/task.cpp:416-418`: `out_of_memory` with the pool mutex `mu` held.
- `ld/region.cpp:42-49`: `VLOCK(region_blocks_lock)` then `out_of_memory`.
- `codegen/prepass.cpp:710`: `VLOCK(unit->inline_size_mutex)` around `codegen_inline_search`, which walks
  function bodies and reallocs (`prepass.cpp:751-757`); on the caller's slot the jump leaves the mutex locked
  while helpers wait on it.
- `common/intern.cpp:338-343`: `init_once` can `job_fail` (reserve) inside `port::once`; a `longjmp` out of
  `pthread_once` leaves it in progress.
All need memory exhaustion (or a `VBUG` in the prepass case), so they are rare; in a one-shot process they do
not matter, in vbuild they turn one failed job into a hung build.  Fix: in `intern.cpp` touch the entry page
before taking the lock (`vaddress_touch`), unlock before failing as `:208` already does for the full table;
the registry above covers the rest.

### [medium] [CONFIRMED] The identifier table is process-wide, never reset, and bounded
`common/intern.cpp:35`: `MAX_ENT` is 6 291 456 ids (three quarters of 2^23); `:272` `COPY_MAX` is 256 MiB of
copied spellings; neither is ever reset, and entries point into source mappings that must therefore stay
mapped for the life of the process (`include/common/intern.h:8`).  When either limit is reached every later
job fails with "identifier table full" (`:119-127`, `:287-288`).  Not recorded in `TODO.md` or `doc/`.  A
single process compiling a large project in-process accumulates the distinct identifiers of all its
translation units; whether a real build reaches 6.3 M is not established by reading (SUSPECTED for the
practical reach: count `intern_count()` at the end of a V8 `v++ --batch`).  Old slot tables are kept for
concurrent readers (`:191`), at most the size of the current one (128 MiB at 2^24 slots).  Fix: the limit is
a property of `VINTERN_ID_BITS` users (tables indexed by id); report the count in `-fcxx-sema2-statistics`
style output first, then decide.

### [medium] [CONFIRMED] Thread-locals as per-job storage; counts per module
`thread_local` declarations (declarations only; the C++ front end's many textual hits are the keyword being
analysed): 157 in all.  vir 38, driver 31, codegen 13, arch/a64 13, pp 11, C 6, port 5, common 5,
include/frontend 5, virtest 5, ld 4, lex 4, arch/x64 3, diag 2, as 2, sema1 1, C++ driver 1; sema2 has none.
`port/task.h:16-19` states the contract ("whatever a job sets in a thread-local, the job clears"); a failed job
clears nothing.  Mutable file-scope statics (regex over `^static`, so anonymous-namespace variables of the
C++-style modules are not counted): about 280; platform/win 57, port 31, C 31, pp 24, vir 20, driver 19, lex 17,
arch/a64 17, ld 10, common 10, codegen 9.

The ten biggest holders of global or thread-local state:
1. `platform/win/pe-linker.cpp:61-75`, `pe-layout.cpp:15-24`, `pe-resolve.cpp`, `pe-write.cpp:27-32`,
   `pe-options.cpp`, `pe-input.cpp`: 57 plain statics, the whole PE link's state; one link at a time per
   process, reset by hand (`pe_write_reset`, `pe-write.cpp:34`).
2. `arch/a64/codegen/opt.cpp:328,616,828,2594`: four thread-local scratch structs with about 20 realloc'ed
   arrays, never freed.
3. `frontend/c/replay.cpp:208,606-611,666,834-840`: process-wide replay caches and counters (16 statics).
4. `frontend/lex/lex.cpp:171-525,986,1916`: the file cache and tables (17), plus a per-thread 64 MiB arena.
5. `port/task.cpp:70-86`: 16 statics, by design.
6. `driver/searchpath.cpp:117,148-149,220,251,291-292,327,337`: nine function-local thread-locals that hold
   the strings a job's `search_directories` point into; valid until the next job on the thread.
7. `driver/output.cpp:114-139`: the thread's assembler, object and object buffer, plus a locked global list.
8. `driver/declaration-cache.cpp:97-103,355-356`: the snapshot cache roots and its memory limit.
9. `codegen/unit-emit.cpp:490-493,1105,1128`: function-local thread-local commit tables and text buffers.
10. `common/intern.cpp:59-63,270-271` and `ld/region.cpp:25-38` (`region_blocks`, `file_maps`: global although
    each link has its own `ld::Context`).

### [low] [SUSPECTED] Search directories point into thread-local buffers that the next job frees
`driver/searchpath.cpp:117-121`: `searchpath_environment_split` frees and replaces `copy[slot]` per job, and
the job's directory list holds pointers into it; `:220,251,327` use fixed thread-local char arrays the same
way.  If any process-wide cache keys on those pointers (the preprocessor's include-directory cache, the header
cache's `psig`) instead of on copied text, a later job on the same thread changes or frees the bytes under
it.  Settle: read how `frontend/pp/include.cpp` stores a search directory in its cross-job tables.

## PERF

### [medium] [CONFIRMED by reading, cost not measured] Every C++ front-end allocation increments one shared atomic
`include/frontend/cplusplus/owned.h:44-66`: `heap_malloc`, `heap_calloc` and `heap_realloc` each do
`heap_calls.fetch_add(1)` on a single process-wide `std::atomic<uint64_t>`, unconditionally, for a statistic
only `-fcxx-sema2-statistics` prints.  n is the number of heap calls of the front end (every `OwnedArray`
growth).  One thread pays a locked add per allocation; several threads compiling in one process (`v++ --batch`,
vbuild) bounce that cache line between cores on every allocation.  Fix: a thread-local counter summed at
report time, or count only when the statistics option is on.

### [low] [CONFIRMED] Private tables differ in load factor and growth, some rehash through the name callback
`common/string-index.h:99-125` rehashes every name through the callback at each growth (it stores no hash);
callers that know the count can `string_index_reserve` (which of the four user files do was not checked).  The private
tables range from half full (most) to fixed size with no growth (`frontend/pp/macro.cpp:66`,
`header-cache-*.cpp`, `include.cpp:425`: `PP_*_TABLE_BITS`), where n is the number of distinct keys in a
process and a full table means an endless probe or a silent miss; not checked per table.

### [low] [CONFIRMED] Growth by one element
`platform/darwin/macho-linker.cpp:658-660,669-671` realloc `got_globals`/`stub_globals` by exactly one entry
per new slot (n = GOT and stub entries of a link, thousands); `ld/objcopy.cpp:1555,1976` likewise per option.
glibc's realloc usually extends in place, so this is cheap in practice; it is listed for the unchecked result
(BUGS).

## MEMORY

### [medium] [CONFIRMED] Scratch job regions keep their peak resident memory for the life of the process
`include/port/job-regions.h:158-169`: a region released as `VJOB_REGION_SCRATCH` is trimmed only when
`job_region_trim_scratch` is set, and only vtest sets it (`bin/vtest/vtest.cpp:1806`); `job_region_keep_bytes`
is likewise lowered only there.  In `v++ --batch` and vbuild every scratch region of every set (codegen: 17 per
context, up to 64 contexts per concurrently compiled unit; `e->records` is 2^24 records of address space) stays
resident at the size its largest function ever needed.  Zeroed regions are trimmed to 4 MiB
(`VJOB_REGION_KEEP`), scratch ones never.  Fix: default `job_region_trim_scratch` on with the existing
throttle (`:167`, every 64th release for base-size regions), or trim when a release leaves more than a few
times the keep size resident.

### [low] [CONFIRMED] Fixed reservations and tables of the layer
`port/reserve.cpp:113`: 16384 range records (about 0.8 MiB of BSS); when they are used up, reservations fall
back to whole mappings that count against `ulimit -v`.  `port/task.cpp:35,74`: up to 512 pool threads, each
with a stack as large as main's (8 MiB by default) and its own thread-local reservations
(`common/intern.cpp:345-351` one `InternCache` of 64 KiB, `frontend/lex/lex.cpp:1916` a 64 MiB arena
reservation, VIR's and codegen's as recorded elsewhere); threads are never retired.
`common/intern.cpp:326-328`: 6.3 M entries of 32 bytes (201 MiB) and 256 MiB of spellings reserved, touched
lazily.

## BUGS

### [medium] [CONFIRMED] `file_write_chunks` reports success after a short write
`include/host-posix/host/file.h:303-333`: after a partial `writev`, the rest of the cut chunk is written with
one `file_write_bytes` (`:324-327`), which is a bare `write(2)` (`:117-120`); only a negative result is an
error, so a second short write drops bytes and the function returns true.  A short `writev` happens when the
disk fills, on a signal, and always once a single call passes 2 GiB - 4096 bytes on Linux.  The one caller is
the object/assembly output of the code generator (`codegen/unit-emit.cpp:1148`).  `EINTR` on `writev` is also
returned as failure.  The Windows version (`include/host-windows/host/file.h:420-426`) has the same hole per
chunk.  Fix: finish with the loop of `port::file_write_all` (move that loop into the host layer).

### [low] [CONFIRMED] Unchecked realloc results
`frontend/c/replay.cpp:47-65` (`VGROW`, `VGROW_SIZE`, and through them `VPUSH`), `ld/eh-frame.cpp:75`,
`platform/darwin/macho-linker.cpp:659,670`, `ld/objcopy.cpp:1555,1976`: the result is stored and used without a
test; out of memory is a null dereference instead of the job's "out of memory".  `VVECTOR_APPEND` fixes each.

### [low] [CONFIRMED] `tree_remove` and `tree_copy` build child paths with an unchecked `snprintf`
`include/port/tree.h:54,133-134`: a child path longer than 4095 bytes is truncated; `tree_remove` then stats
the truncated name, usually finds nothing, returns true for it and fails at the parent's `rmdir`.  It would
remove a different entry only if the truncated name exists.  All 23 includers of `tree.h` are in `bin/vtest`,
so this is test tooling.  Fix: compare `snprintf`'s result with the buffer size and return false.

### [low] [CONFIRMED] `intern_cstr`'s check and message disagree
`common/intern.cpp:295-299`: the buffer is 80 bytes and the test `n + 16 > sizeof(b)` admits 64-byte strings,
while the message and `intern.h:43` say "< 64 bytes".  Harmless; one of the two is wrong.

### KNOWN
- `port/fault.cpp` replaces `reserve.cpp`'s SIGSEGV handler without chaining: `TODO.md:74` (R24-51).
