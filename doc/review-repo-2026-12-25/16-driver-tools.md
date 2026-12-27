# driver, tools, build system, test runner — review notes

Reviewed at `cd7bcd5cb3` (main `1a884b98a4`), by reading only.  Nothing was built or run.
"KNOWN" = recorded in `TODO.md`, `doc/STATUS.md`, a `doc/PLAN-*.md` or `doc/REVIEW-repo-2026-12-25.md`.

## Coverage

(kept current; the final state is at the end of this section)

Read in full:
- `src/driver/` (10,939 lines without the generated `.inc`): `job.cpp` 1274, `cmdline.cpp` 2077, `pch.cpp` 919,
  `declaration-cache.cpp` 780, `link-linux.cpp` 499, `predef.cpp` 453, `searchpath.cpp` 366, `tokcmp.cpp` 325,
  `driver-internal.h` 276, `output.cpp` 250, `link-request.cpp` 225, `target-x64.cpp` 225, `optimization.cpp` 181,
  `depfile.cpp` 149, `input.cpp` 105, `job-buffer.cpp` 90, `explain.cpp` 80, `warning-groups.cpp` 77,
  `target-a64.cpp` 62, `x86-predefines.h` 52, `README.md` 5.
- `src/include/driver/`: `driver.h` 121, `declaration-cache.h` 68, `options-help.h` 45.
- `src/bin/v++/v++.cpp` 457.
- `src/bin/vbuild/` (4,319): `build.cpp` 1274, `manifest.cpp` 697, `prefix.cpp` 652, `scan.cpp` 574, `link.cpp` 344,
  `main.cpp` 333, `vbuild.h` 272, `scan.h` 140, `server.cpp` 33.
- `src/common/fail.cpp` (the failure path the driver jumps on).

- vtest core (of 64,071 lines in 185 files): `check.h` 82, `check.cpp` 558, `fixture.h` 164, `fixture.cpp` 132,
  `collect.cpp` 833, `collector.cpp` 826 (lines 1-830 less `describe`), `check-conditional-operator.cpp` 70.
- Build: `src/CMakeLists.txt` 136, `src/sources.cmake` 92, `cmake/modules.cmake` 49, `cmake/vbuild-vccrt.cmake` 39,
  `cmake/tools.cmake` 126.
- `doc/PLAN-no-clang-in-tests.md` 46.

Sampled (function lists, the parts named in a finding, greps):
- `src/driver/link-mingw.cpp` 367 (header and option loops only).
- vtest: `vtest.cpp` 1968 (the atexit shims, the in-process compile, the function list), `suite.cpp` 1696 (verdict
  kinds, the exit status), `cli.cpp` 666, `native.cpp` 238, `named-run.cpp` 248, `macho-run.cpp` 459, `msvc-run.cpp`
  181 (function lists only: NOT read in full, against the task's "in full"), `suite-eh-lsda.cpp`,
  `suite-vlink-msvc-cmdline.cpp`, `check-std-headers.cpp`, `check-names.cpp`, `check-host.cpp`, `check-lint.cpp`,
  `check-anchors.cpp`, `check-syntax-audit.cpp` (their lists and baseline readers).
- `src/tests.cmake` 471, `src/ci-tests.cmake` 195 (greps), `doc/PLAN-build.md` 196 (State), `doc/STATUS.md` 170
  (the module table), `doc/REVIEW-repo-2026-12-25.md` 1177 and `TODO.md` (greps for KNOWN).
- `bin/virtest` 2,894, `bin/virprove` 2,731, `bin/viralloc` 854, `bin/vasm` 279, `bin/lextest` 442: sizes and
  functions over 150 lines only.
- `src/scripts/` (38 entries), `src/tools/` (21), `packages/` (25 files): listed, and who references each.

Not read: the generated `driver/warnings.inc` 1196, `x86macros-data.inc` 368, `explain.inc` 304; vtest's
`run-record.cpp` 1356, `snapshot*.cpp`, `test-list.cpp` 766, `directive.cpp`, `option.cpp`, `host*.cpp`,
`object-check.cpp`, `asm-shapes.cpp`, `regex.cpp`, and all `suite-*.cpp` and `check-gen-*.cpp` bodies beyond the
samples above (about 55,000 lines); `unit-tests.cmake`, `cmake/flags.cmake`, `host.cmake`, `test-list.cmake`,
`fuzz.cmake`, `CMakePresets.json`; the workflows' bodies; the scripts' and generators' bodies; `doc/TESTING.md`,
`doc/BUILDING.md` (only grepped for stale names: none found); the contents of `packages/ports/*`.

## State of the module

The driver is one job function (`driver::job_run`) behind a 300-row option table, in good shape for one job per
process and visibly older than its hosts: its per-thread statics, hand-kept option lists and two-frame `setjmp`
were written for a process that exits, while today vtest runs thousands of jobs per process, `v++ --batch` and
`vbuild --shared-prefix` run jobs on threads, and a prefix or PCH job nests a second `Job` on the same thread.
vccd, its shims and `src/utils` are gone (`d2324d53e9`) and nothing replaced the server; three hook fields, one
double write of every fatal error and AGENTS.md's whole Layout/Build section still describe it.  vbuild is a
4,300-line prototype on the allocating C++ library by a written exemption; its graph, log and scanner are
string-keyed maps with per-edge recomputation, so a no-op build of a V8-size tree does millions of allocations, and
it has no registered test and is in no CI job.  vtest is the whole test system (64k lines): one registry, but three
case models bridged into each other, two copies of the in-process loader's exit shims, a 747-line `suite_main`, and
1,100 rows of skip tables and baselines that the house rules forbid.  The build files list every test twice
(ctest and CI) and still talk about a Makefile.

## DUPLICATION

### [medium] [CONFIRMED] What a command-line word means is written in at least nine places
- The table: `driver/cmdline.cpp:888-1475` (`option_defs`, about 300 rows with an `ArgKind`).
- `driver/link-request.cpp:13-53` `link_option_takes_value` (31 names) and `:57-151` `option_takes_value` (87 more):
  which options take a separate value, by hand, to classify a line as compile or link.
- `driver/pch.cpp:166-191` (`with_value` in `pch_arguments`) and `:813-852` (`pch_prefix_line`): the same question a
  third and fourth time, with shorter lists (see BUGS: the lists disagree with the table).
- `driver/job.cpp:851-866` `several_inputs_possible`; `job_run_several` parses the whole line once to classify and
  again for each input.
- `driver/target-x64.cpp:22-159` scans `argv` again for every `-m` option after `cmdline_parse` has seen it, and
  overwrites what the table rows stored (`no_sse`, `no_sse2`, `no_mmx`; `general_regs_only = 0` at `:216-220`), so
  the rows at `cmdline.cpp:1308-1322` are dead stores on x86-64 and `predef.cpp:399` tests a flag that is always 0 there.
- `driver/link-linux.cpp:135-192`, `:250-284`, `:329-426`: three loops over `argv` in one function;
  `driver/link-mingw.cpp:92-124`, `:176-190`, `:239-257`: the same shape again.
- `bin/vbuild/build.cpp:216` `compile_mode`, `:1000-1013` `verify`, `bin/vbuild/prefix.cpp:418-441` `plan_prefixes`,
  `bin/vbuild/scan.cpp:97-120` (`-D`, `-I`, `-iquote`, `-isystem`, separate and joined), `bin/vbuild/link.cpp:214-260`.
- Source suffixes: `cmdline.cpp:1626` `has_cxx_suffix`, `:1634` `input_is_source`, `link-request.cpp:153`
  `link_is_source`, `vbuild/link.cpp:252` (`.c .cc .cpp .cxx .S .s`), `vbuild/prefix.cpp` `is_header`/`ends_with`.
- `bin/vbuild/main.cpp` has its own parser for ninja's options; `bin/v++/v++.cpp` uses `common/cmdlib.h`'s
  `CmdlibOption` table for its own.

Harm: an option added to the table is not known to the link classifier, the PCH recipe, vbuild's grouping or the
scanner until someone remembers each list; two of the bugs below are exactly that.  Smallest fix: export one
`driver::option_lookup(word) -> {kind, takes_value, class}` from the table and have `link-request.cpp`, `pch.cpp`
and vbuild ask it; delete the hand lists (about 250 lines).

### [medium] [CONFIRMED] The Linux x86-64 link line is built twice, the GCC installation found three times
`driver/link-linux.cpp:113-497` (`linux_link_run`: crt objects, `-L` order, `-lgcc_s -lgcc -lc`) and
`bin/vbuild/link.cpp:157-336` (`link_driver`: the same line from the same knowledge, then `ld::ld_main`).
GCC's directory: `driver/searchpath.cpp:36-93`, `driver/link-linux.cpp:43-63`, `bin/vbuild/link.cpp:46-59` (this one
takes `atoi` of every entry under `/usr/lib/gcc/x86_64-linux-gnu` only; the driver's two try several triples and
versions 30..4, with 20-35 `access()` calls per C++ job, uncached).  Harm: three answers to "which libstdc++" that can
differ (a header set from one GCC, `crtbegin.o` from another); a fix to the link line lands in one.  Smallest fix:
`vbuild --link` calls the driver's link entry; one `gcc_installation()` in `driver/`, found once per process.

### [low] [CONFIRMED] Response files are expanded in vbuild by its own reader
`bin/vbuild/link.cpp:104-154` (`expand_response_files`, quotes and backslashes) beside
`common/response-files.cpp` (`common::response_files_expand`, which `driver/link-linux.cpp:127` uses).  The two must
agree on quoting or a link gets different words than the compile did (not compared rule for rule).  Fix: call the
common one; delete 50 lines.

### [low] [CONFIRMED] Smaller repeats
- "grow until `pp::file_names` fits": `driver/depfile.cpp:845-853`, `driver/pch.cpp:224-231`; `tokcmp.cpp:495` caps
  at 4096 names instead.
- `driver/pch.cpp:553-570`: the loop that skips the recipe's "arguments" lines is written twice in a row (the second
  never runs).  Delete one.
- `driver/pch.cpp:110-119`, `:447-456` and `define_state`: three scanners of `#define` lines.
- `driver/pch.cpp:720`: the recipe's magic string as a literal a second time.
- vbuild: "cd DIR && CMD" parsed in `build.cpp:285-296` (`Edge::kind`) and `:350-371` (`driver_argv`); the wrapper
  lists differ (`classify_words:232` knows `ccache`, `sccache`, `env`, `VAR=`; `driver_argv:375` only `ccache` and
  `sccache`), so `env CC=... g++ -c` is classified as a compile and then not rewritten the same way.
- vbuild: read-a-whole-file through `ifstream` + `stringstream` (two copies of the text) in `build.cpp:491-496`,
  `prefix.cpp:221`, `manifest.cpp:498-502`, `:576-582`, `scan.cpp:142-145`; `port/file.h` maps files.
- vbuild: `starts_with`/`ends_with` helpers per file (`link.cpp:25`, `prefix.cpp`, `build.cpp`).

## ARCHITECTURE

### Largest files and functions (this module)

| File | Lines | | Function | Lines |
|---|---|---|---|---|
| `bin/vtest/` (185 files) | 64,549 | | `driver/cmdline.cpp` `option_defs` (table) | 888-1475, ~590 |
| `bin/vtest/check-gen-syntax-views.cpp` | 2,059 | | `driver/link-linux.cpp` `linux_link_run` | 113-497, ~385 |
| `driver/cmdline.cpp` | 2,077 | | `driver/predef.cpp` `predef_build` | 131-451, ~320 |
| `bin/virprove/translate.cpp` | 2,045 | | `driver/pch.cpp` `pch_use` | 295-599, ~305 |
| `bin/virtest/virtest.cpp` | 2,014 | | `bin/vbuild/prefix.cpp` `run_prefix_group` | 582-790, ~210 |
| `bin/vtest/vtest.cpp` | 1,968 | | `bin/vbuild/build.cpp` `Builder::run` | 1079-1263, ~185 |
| `bin/vtest/check-spec-refs.cpp` | 1,759 | | `bin/vbuild/link.cpp` `link_driver` | 157-342, ~185 |
| `bin/vtest/suite.cpp` | 1,696 | | `bin/vbuild/scan.cpp` `Scanner::read` | 136-252, ~115 |
| `bin/vtest/asm-shapes.cpp` | 1,652 | | `driver/job.cpp` `job_build_cc_options` | 567-674, ~110 |
| `bin/vtest/suite-cxx-sema.cpp` | 1,647 | | `bin/vbuild/manifest.cpp` `Parser::parse_build` | 387-487, 100 |
| `bin/vtest/suite-builtin-consistency.cpp` | 1,402 | | `driver/declaration-cache.cpp` `snapshot_restore` | 461-551, 90 |
| `bin/vtest/run-record.cpp` | 1,356 | | `bin/vbuild/build.cpp` `Runner::run` | 704-789, 85 |
| `driver/job.cpp`, `bin/vbuild/build.cpp` | 1,274 each | | | |

### [medium] [CONFIRMED] AGENTS.md describes a tree that is gone (KNOWN in part: REVIEW-repo "Not mentioned at all ...")
`git log --oneline -- src/server` and `-- src/utils` both end at `d2324d53e9 Remove vccd`.  There is no `src/server/`,
no `src/utils/` (fixdep, ar, shell), no top-level `ci/` and no top-level `bench/`: the scripts that are left are in
`src/scripts/`, the generators in `src/tools/`, the tests are `vtest` suites registered in `src/tests.cmake` and
`src/ci-tests.cmake`, CI is `.github/workflows/*.yml`.  Nothing replaced vccd as a server: the long-lived processes
today are `v++ --batch` and `vbuild --shared-prefix` (OWNERSHIP below).  What still serves the removed pieces:
- `include/driver/driver.h:11` "(server/, bin/)"; `:36-37` and `include/frontend/cplusplus/owned.h:894-895`
  "vbuild --prefix-server forks there" (no such option: `rg prefix-server src/bin` is empty).
- `driver::Environment::cxx_boundary`, `cxx_probe`, `cxx_probe_context` (`driver.h:38-43`): no caller sets them
  (`rg -n "cxx_boundary|cxx_probe" src` finds only the declarations and `job.cpp`'s reads, tests included) - the
  hooks of the removed prefix server, CONFIRMED dead, with the `job.cpp` branches that call them.
- `doc/PLAN-build.md:25` says prefix members "fork from one process"; `bin/vbuild/prefix.cpp:634` runs them on
  `port::Thread` workers of the vbuild process (no `fork(` in `bin/vbuild`).  So one crashing member (SIGSEGV, or
  `job_fail` reached with `job_jb` unset, which is `exit(1)`, `common/fail.cpp:37`) ends the whole build.
- `common/fail.cpp:33` "(the server's log too)": `job_fail` writes every error a second time to the process's
  stderr when the job's fd is not 2; with vccd gone that doubles each failure text under `v++ --batch` and under
  vtest's in-process compiles (`bin/vtest/check.cpp:442`, `vtest.cpp:190`).
- `include/frontend/lex/lex.h:128` field `fixdep` "utils/fixdep.cpp's CONFIG_ names"; `src/ci-tests.cmake:158` comment
  on the vcc shim and vccd.
- File header comments in `driver/` still name `job.c`, `searchpath.c`, `predef.c` and the C names `driver_*`.
- No `protocol.h`, `VCC_DELEGATE` or shim source is left in `src/` (rg).
Smallest fix: delete the three hook fields and their reads, the `fixdep` field if unread, the second write in
`job_fail`; rewrite AGENTS.md's Layout and "Build and test" from `src/tests.cmake` (see the bench sample below).

### [medium] [CONFIRMED] The declaration cache is the C front end's, kept in the driver
`driver/declaration-cache.cpp` includes `frontend/c/ccint.h` and names 21 arrays and about 45 fields of
`cc::Context`; `frontend/c` calls back through `include/driver/declaration-cache.h`.  A cycle driver <-> frontend/c,
and every field added to `cc::Context` must be remembered in `snapshot_restore` (`:461-551`).  Smallest fix: move the
file to `frontend/c/` (no code change), then make the kept/restored split a struct inside `cc::Context` so the
restore is one assignment.  (R24-32 in TODO.md asks whether the C replay machinery stays at all.)

### [medium] [CONFIRMED] The kernel is hard-coded into the driver's defaults
- `driver/cmdline.cpp:406-411`: `-D__KERNEL__` sets `job->vcc_kernel` (also `-fvcc-kernel`), which changes code
  generation (`codegen/walk/expression.cpp:3677`; `cc.h:651`: "error() calls left after folding are dropped").  A
  user's `-D` changes semantics.
- `driver/predef.cpp:207,316,425`: the aarch64 Linux base predefine table is the kernel's configuration (gnu11,
  `-fshort-wchar`, `-mgeneral-regs-only`), patched back for every hosted job.
- `driver/warning-groups.cpp` exists for kbuild's `cc-option`; `target-x64.cpp:109-113` "the kernel's" switches.
House rule: no hard-coding for one project.  Smallest fix: generate the hosted table as the base and let the
kernel's flags derive theirs; make `vcc_kernel` an attribute-driven behaviour or the explicit option only.

### [low] [CONFIRMED] Dead and vestigial pieces in the driver
- `job.cpp:357,479,530-533,681-687`: `#ifdef __cplusplus` / `#ifndef __cplusplus` branches in a `.cpp` file.
- `optimization.cpp:95-100`: `-fvir-cxx-skip-body` accepted and ignored; `-fvir-cxx=` has one value.
- `searchpath.cpp:270`: `(void)job->hosted;`.
- `tokcmp.cpp` (325 lines: `--cmp`, `--vcc-tokhash`, `--vcc-tokcount`, `--vcc-cmp-nocache`, `--vcc-layout-checks`):
  test aids for `src/scripts/vcc-diff.py` compiled into the product driver; they print with `printf`/`perror`, not
  the job's descriptors, and toggle `lex::identifiers_not_interned`.  They belong in vtest.
- `searchpath.cpp:322-352` `#ifdef VCC_RESDIR` and `:203` `strstr("/lib/clang/")`: the hosted Linux header path
  depends on clang's resource directory found at build time (`cmake/host.cmake:46`), against "no clang dependency at
  run time".
- `cmdline_check` answers "clang version 23.1.6" and "LLD 23.1.4" from literals.
- `uses_sema2` (`job.cpp:146-160`): KNOWN.

### [medium] [CONFIRMED] vbuild is a host-library program by an explicit exemption, and now hosts the compiler
`bin/vtest/check-std-headers.cpp:26-30`: the `exempt` list holds `"src/bin/vbuild/"` and `"src/bin/virprove/"`,
with the comment "the host-only tools that link clang or Alive2, and vbuild" - so the exemption is on purpose but has
no reason written for vbuild (virprove links Alive2; vbuild links neither).  `vbuild.h:7-8` still calls it "a
prototype in hosted C++20 with the standard library".  KNOWN as a question (REVIEW-repo A13); this settles it.
It matters because `vbuild --shared-prefix` runs `driver::job_run` on `std::thread`s inside that process
(`prefix.cpp`), so a `std::bad_alloc` or any exception from vbuild's containers unwinds through nothing that handles
it while compiler threads hold job regions.  The code also uses by-reference lambdas throughout (`scan.cpp:102,161,
273,366`, `link.cpp:177`, `manifest.cpp:449`, `build.cpp`), against "plain loops, no lambdas".  Smallest step: write
the reason next to the exemption or remove it with a plan; keep the std containers out of the part that shares a
process with compiles (prefix.cpp's group runner).

### [low] [CONFIRMED] `bin/vbuild/server.cpp` is not a server; `scan.cpp`'s header is wrong
`server.cpp` (33 lines) is `vbuild --compile`: one `job_run` in a subprocess.  `scan.cpp:1` says "vbuild's reader of
a build.ninja file"; the file is the textual include scanner (the manifest reader is `manifest.cpp`).  Rename
`server.cpp` to `compile.cpp`, fix the comment.

### vbuild: how prefix groups are chosen (asked for; nothing project-named found)
`prefix.cpp:411-502`: the group key is the compile's argv without `-c`, `-o`, `-MF`, `-MT`, `-MQ`, `-MD`, `-MMD`
words.  Left out: `-g*` other than `-g0`, `-include`, `@rsp`, `-MD` without `-MF`, sources not `.cpp/.cc/.cxx`,
edges in a pool, with an rspfile or with a `cd`.  A group needs 2 x `kShared` (10) members; a header goes in when 10
sources include it and it is guarded, ordered by mean first-include position; `kDrops` 60, `kTries` 4.  Eligibility
is a textual scan (`scan.cpp`: both branches of every conditional, macros compared by name) plus one compile per
candidate; results in `.vbuild-verified` and `<prefix>.compiler-headers` in the build directory.  Project-specific
only in two places: `build.cpp:252-262` names GN's `link_wrapper`/`solink_wrapper` scripts (classification), and
`emits_nothing` reads ELF64 x86-64 only.  Two limits worth writing down in PLAN-build.md:
- groups form only while `runner.running == 0` (`build.cpp:1154-1156`), so compiles that become ready after the first
  wave (generated headers first, as in V8 and Skia) never get a prefix;
- `-g` builds never do (KNOWN: sema1 only, REVIEW-repo line 371).

## OWNERSHIP

### Long-lived processes that compile more than one unit today (asked for)
- `v++ --batch` (`bin/v++/v++.cpp:76-90`): jobs on `port/task`'s pool threads, one `job_run` each; shares the header
  cache, identifier table and the C declaration cache across jobs.
- `vbuild --shared-prefix` (`bin/vbuild/prefix.cpp:582-790`): the vbuild process itself compiles the prefix
  (`Environment::cxx_prefix_out`) and then the members on threads with `env.cxx_prefix = built`.  Without the flag
  every compile is a `vbuild --compile` subprocess (`server.cpp`, re-exec of `/proc/self/exe`).
- `vtest`: suites compile in process on the pool (`vtest.cpp:190,458`, `check.cpp:442`, `snapshot.cpp:171`), thousands
  of jobs per process.  So vtest is the heaviest user of "a second job starts clean", and of the failure path.
- `link-linux.cpp`/`link-mingw.cpp` and `job_run_several`: several `job_run` in sequence on one thread.
- Nothing forks a prefix parent any more (`--prefix-server` is gone, above).

### [medium] [CONFIRMED by reading; the general hazard is KNOWN, REVIEW-repo "A jump skips all of it"] What a failed job leaves behind
`job.cpp:1205-1265`: two `setjmp` frames, the first on a `static thread_local jmp_buf jo` (`:1219-1232`), the second on
`jb`; `job_cleanup` runs after either.  Not covered by it:
- `job.cpp:374-446`, `:507-528`: the C++ boundary's delta job (`calloc` of a ~45 KB `Job`, a 64 KB `defines` buffer)
  and its `delta_regions` (four 16 MB job regions taken from `driver::buffer_pool`) are released by
  `cxx_delta_release(&boundary)`, a local of `job_compile_cplusplus`; a `job_fail` between take and release never
  returns them.  One failed PCH or prefix job = four regions lost to the pool.  Fix: hang the boundary on `Job` and
  release it in `job_cleanup`.
- `job.cpp:691-719,1251`: the output descriptor is closed on the jump only when `job->output_temporary_fd` was set
  (the rename path); with `direct_output` (what vtest and vbuild pass) or a non-regular target the fd leaks, one per
  failed job.  Fix: always store the fd in `Job`.
- First frame: a failure inside `pp_open` leaves the half-open pp context (the local `p` is still null) unclosed; in
  the second frame `pp::diag_summary_print(p)` and `pp_close(p)` run on a context stopped mid-directive.  SUSPECTED
  harmless for pp (regions), settle by reading `pp_close`.
- `output.cpp:597-633`: the object state goes back to the free list with a half-built object; the list never
  shrinks and each state reserves 4 GB of address space (`DRIVER_OBJECT_BUFFER_CAPACITY`).  SUSPECTED fine if every
  taker resets it; settle by reading `object_state_take`'s reset.
- `output.cpp:543-552` `output_file_write`: the fd is not closed when `output_write_all` fails.

### [medium] [SUSPECTED] Two live jobs on one thread share `static thread_local` storage
A C++ job with a prefix or PCH runs a second `Job` (the delta) on the same thread, so function-level thread_locals
are shared between two live jobs:
- `searchpath.cpp:148-149` `static thread_local const char **dirv; dircap`: `searchpath_alloc` for the delta
  (`job.cpp:417`) may `free`/re-allocate the array the outer job's `pp::Opts::dirs` points into; `job.cpp:527`
  `pp::options_restore(p, &job->pp_options)` then restores pointers into it, and pp reads `options->dirs` at
  `frontend/pp/include.cpp:184,769` and `translation-unit.cpp:320`.
- `searchpath.cpp:117` `static thread_local char *copy[2]` (the `CPATH` copy, freed by the next call);
  `:220,251,291-292,327,337` cached C++ directories, SDK, GCC lists.
- `cmdline.cpp:334` `static thread_local std::array<char,4096> q` in `handle_dep_target`: `job->dependency_target`
  points into it although `Job` has `dependency_target_buffer`; the delta's parse of the same `-MT` rewrites it
  (same text, so benign today) and a target over 4095 bytes is cut silently.
- `pch.cpp:856` thread_local `prefix`; `frontend/cplusplus/driver/compile.cpp:1324` `static thread_local pp::Opts kept`
  (KNOWN, REVIEW-repo O8).
Settle: whether the outer job reads `dirs` after the delta's `searchpath_alloc` when `5*per > dircap` (a delta with
more `-I` than the outer line never happens today since both come from the same argv; then the harm is only latent).
Fix regardless: these belong in `Job` (the arrays exist there already for most).

### [low] [CONFIRMED] Region slot 3 has three owners
`job->include_macros_text` (`&buffer_region[3]`), `depfile.cpp:854` and `pch.cpp:216` all build in
`driver::buffer_region[3]`; `pch.cpp` copies the macros to `malloc` first and says so; its own `Buffer b` is never
freed.  Correct by statement order only.  Fix: a fifth region or `Job`-owned buffers.

### [low] [CONFIRMED] Declaration cache: process-global, grows to its cap, read through `getenv`
`declaration-cache.cpp:616-623` reads `VCC_DC_MAX_MB` (default 256 MB) and `VCC_NODC` from the process environment,
not `Environment` (AGENTS.md: "nothing is read from the environment" is said of the build, but a batch process's
jobs cannot differ).  Trie nodes and snapshots are never freed; the key is a header-cache entry pointer (SUSPECTED
stale if an entry is dropped and its address reused in a long-lived process; settle by reading whether header-cache
entries are ever freed).  `:355-356` a thread_local `snapshot_image_buffer` of at least 16 MB per thread, never
unmapped.  `:557-565` the options signature hashes the raw bytes of `cc::Options` up to `outfd`, padding included
(a miss, not a wrong hit, as long as the struct is zero-initialised everywhere - SUSPECTED).

### [low] [CONFIRMED] Process globals a job writes
- `cplusplus::process_ends_after_job` (`owned.h:896`): a plain `bool` written at `v++.cpp:455` and cleared at
  `job.cpp:879-880`; any second thread compiling C++ in that process (vtest) races on it.  Make it a field of
  `Environment`.
- `driver::direct_output` thread_local set at `job.cpp:1197`, never reset: the next job on the thread inherits it
  until it sets it again (it always does today).
- `input.cpp:728-729` thread_local `ib` and `pch.cpp:201-202` `names`/`cap`: grown, never shrunk or freed
  (`depfile.cpp:839` deliberately frees its own).
- `input.cpp:790`: device/pipe detection resolves against the process's cwd, not `env->cwd`.
- No predefine cache exists: `predef_build` rebuilds and re-lexes the text per job (clean, and a cost: PERF).
- OK: `common::job_fail_fd`, `job_name`, `job_internal_error`, `job_jb` are thread_local and reset in `job_cleanup`.

### [low] [CONFIRMED] vbuild: detached threads outlive the object they point into
`build.cpp:653-701`: one detached `std::thread` per started edge captures `this` (the `Runner` on `Builder::run`'s
stack) and `verified` by reference and still runs (`OwnCommands::finish`, destructors) after it pushed its
`Finished`; `main` can save the log and return while one is in its tail.  Fix: joinable threads in a small pool, or
`port/task`.

### [low] [CONFIRMED] vbuild: state files written in place
`scan.cpp:565-572` `Verified::save` and `build.cpp:460-483` `BuildLog::save` truncate and rewrite
(`std::ios::trunc`); an interrupt (Ctrl-C during the save of a 100+ MB log) leaves a cut file, read back as a shorter
log, so those outputs rebuild.  `Verified::save` reads `changed_` and the map without the mutex.  Fix: write to a
temporary and rename.

## PERF

### [medium] [CONFIRMED] vbuild copies every edge's dependency list on each dirtiness check
`build.cpp:955` `deps = it->second.deps;` copies a `vector<std::string>` (about 1,500 headers per V8 unit) per edge;
`:964` `state.node(d)` then hashes each path again to find or create its `Node`.  n = edges x deps: a no-op build of
2,200 units allocates about 3.3 M strings before it can say "no work to do".  Fix: iterate the log's vector by
reference; intern deps to `Node *` at load.

### [medium] [CONFIRMED] vbuild rewrites the whole log after every build and loads it twice
`build.cpp:1245` calls `BuildLog::save` unconditionally (`:460-483` rewrites every entry, each dep path spelled per
output); `main.cpp:612-631` loads the log and runs `build()` twice when the manifest has a regeneration edge (every
CMake and GN tree), so two saves.  `load` (`:420-458`) splits each line into a `vector<string> fields` and copies each
into `deps` (two allocations per dep).  Fix: append-only log as ninja's (`.ninja_deps` with path ids), save only
when something ran.

### [low-medium] [CONFIRMED] `Edge::kind()` and `Edge::command()` recompute per call
`build.cpp:276-297` evaluates `command()` (`manifest.cpp:667-695` `Edge::get`: `std::map` lookups, recursive string
building, `shell_escape` of every input for `$in`) and re-splits the shell line on every call; callers:
`start_prefix_groups`, `Runner::run` (three times), `verify`, `record`, `is_dirty` (hash).  4-8 evaluations of a
multi-KB command per edge, more for link edges whose `$in` is thousands of paths.  Fix: compute command, hash,
kind and argv once on the `Edge`.

### [low-medium] [CONFIRMED] Manifest loading allocates per character and per path component
`manifest.cpp:201-259` `read_eval` appends to a `std::string` one char at a time and makes an `EvalString` (a
`vector<Piece>` of strings) per path; `:73-105` `canonicalize_path` builds a `vector<std::string>` of components for
every path of every edge; `:437-453` every edge gets its own `Scope` (an `unordered_map`) and a `std::map` of
bindings; the file text exists three times while parsing (`stringstream`, `ss.str()`, moved into `Parser`).
n = paths in the manifest (V8: millions).  ninja does this with `StringPiece`s over the mapped file and
canonicalises in place.  Fix: map the file, parse over `string_view`, canonicalise in a reused buffer.

### [low] [CONFIRMED] Smaller
- `build.cpp:830-859` `Builder::want`: cycle detection by linear scan of the DFS stack per node (quadratic on deep
  graphs), recursion as deep as the graph.  `:1067` `waiting.erase(std::find(...))` per prefix member.
- One OS thread per running edge (`build.cpp:653`); `prefix.cpp` `drop_unfit`/`system_headers`: one compile per
  candidate header or system name.
- `scan.cpp:136-252` `Scanner::read` inserts every identifier of every file into up to three
  `unordered_set<std::string>` (see MEMORY) and re-reads through `istringstream` + `getline`.
- `cmdline.cpp:1564-1605` `match_prefix_option`: linear over ~300 rows with `strlen`/`strncmp` per non-exact
  argument; n = argc (200-300 for V8/Skia lines) x 300.  Sort the prefix rows or switch on the second character.
- PCH: a unit that uses a vcc PCH reads the recipe twice (`pch_prefix_open`, then `pch_use` in the delta) and stats
  every recorded input (500-2000).
- `predef.cpp`: x86 jobs append `#undef` (+ `#define`) for every feature macro per job; the text is rebuilt and
  lexed per job.  A per-process cache keyed on the flags that feed it would remove both.
- `searchpath.cpp:36-93`: the GCC probe (20-35 `access()` calls) per C++ job; cache per process.

## MEMORY

### [medium] [CONFIRMED mechanism, size estimated] vbuild's log holds every dependency path once per output
`BuildLog::entries` is `unordered_map<string, LogEntry>` with `deps` a `vector<std::string>`; `record()`
(`build.cpp:1038`) copies the entry for each output.  V8-size: 2,200 outputs x 1,500 deps = 3.3 M strings of ~80
bytes: about 400 MB of heap and a text log of about 260 MB, read and rewritten each build.  ninja holds 3.3 M
4-byte ids.  Fix: deps as `Node *` (or ids into one path table), log in ninja's deps format.

### [medium] [SUSPECTED] vbuild's scanner keeps three or four string sets per header
`scan.h` `File`: `words`, `code`, `calls`, `tested` (`unordered_set<std::string>`), filled for every file a group
reaches and kept for the `Scanner`'s life; `closures_` then holds vectors of them and `system_` the union.  A header
with 3,000 distinct identifiers costs about 3 x 3,000 x ~56 bytes = 0.5 MB; 2,000 headers = 1 GB in the worst case.
Settle by `vbuild -d report` on V8 with `--shared-prefix`.  Fix: intern identifiers to 32-bit ids, sorted arrays or
bitsets per file.

### [low] [CONFIRMED] Driver job footprint
`Job` is about 45 KB (`output_temporary` 4200, `prefix_map_buffer` 4096, `pch_header` 8192, `sysroot_directories`
4 x 4200, `dependency_target_buffer` 4096, `depfile_name_buffer` 4200, ...), on the stack per job and `calloc`ed for
a delta; four 16 MB regions per job thread; 4 GB reserved per pooled object state; `tokcmp.cpp` 64 KB stack
buffers; the declaration cache up to 256 MB (above).  None is large next to clang; the 4 GB reservations count
against `ulimit -v` budgets in a many-threaded vtest or batch run (address space, not RSS).

### [low] [CONFIRMED] vbuild graph node sizes
`Edge`: a `std::map<string,string>` of bindings, three vectors, plus its own `Scope`; `Node`: `std::string path`,
`vector<Edge *> out_edges`, held by `unique_ptr` in an `unordered_map<string, unique_ptr<Node>>` (the path stored
twice).  About 300-400 bytes per node and more per edge against ninja's ~100.  At 50 k edges this is tens of MB:
acceptable, but the path duplication is a one-line fix (`unordered_set` keyed by the node's own path).

## BUGS

### [medium] [CONFIRMED by reading] `-MT` or `-MQ` as the last word crashes the driver
`cmdline.cpp:1987-1996`: a `Separate` option with a `Handler` store is called with `val == nullptr` when no word
follows; `handle_dep_target` (`:332-350`) dereferences it.  Other `Separate` options without a value (`-o`, `-MF`
last) are dropped silently where clang says "argument to '-o' is missing".  Fix: one check in the `Separate` arm
that reports clang's error.

### [medium] [CONFIRMED by reading writer and reader] A vcc PCH replays `-isystem DIR` style options wrongly
`pch.cpp:164-196` `pch_arguments` keeps an option word but skips its separate value unless the option is in its own
short list (`a[0] != '-'` words are dropped): `-isystem DIR`, `-I DIR`, `-D X`, `--sysroot DIR`, `-target T` lose
`DIR`.  `pch_prefix_line` (`:801-802`) replays the words, so in `cmdline_parse` the bare `-isystem` takes the next
recorded option as its directory.  CMake writes `-isystem DIR` in two words.  Fix: ask the option table for the
kind (DUPLICATION, first item).

### [medium] [SUSPECTED] vbuild replaces any `*-gcc`, `*-g++`, `*-cc` with its own compiler
`build.cpp:200-213,722-744` `is_driver` matches the program's suffix, so `aarch64-linux-gnu-gcc -c` or
`arm-none-eabi-gcc -c` is compiled by vbuild's host-target compiler with no `--target` derived from the name: wrong
objects, found only at link.  The program is `/proc/self/exe` (Linux only).  Settle: run a cross build's one edge
with `-n -v`.  Fix: take the triple from the prefix or leave prefixed drivers alone.

### [medium] [SUSPECTED] vbuild's link depfile lists option operands as dependencies
`link.cpp:177-213` `pass`: an argument from `-Wl,` or `-Xlinker` that does not start with `-` is pushed to `objects`
and so into the depfile (`:319-321`).  `-Wl,-rpath,/dir` gives the directory `/dir`, `-Wl,-soname,libx.so.1` the
name `libx.so.1`, `-Wl,-z,relro` the file `relro`, `-Wl,-Map,out.map` the map the link itself writes.  A missing or
ever-newer dependency makes the edge dirty on every build.  Only when the command passes `--dependency-file=`
(CMake 3.27+ does for GNU-like linkers).  Settle: one CMake project with an rpath, `vbuild` twice.  Fix: a table of
linker options with operands (lld's own: `ld/` has it) instead of "does not start with `-`".

### [low] [CONFIRMED by reading] vbuild: rule variables that name each other recurse without bound
`manifest.cpp:667-695` `Edge::get`: only a variable naming itself falls back to the enclosing scope (`:687`);
`a = $b` with `b = $a` in a rule recurses until the stack ends (ninja reports "cycle in rule variables").
`parse_include` (`:489-512`) has no depth limit either: a file that includes itself overflows the stack.  Fix: a
depth counter in both.

### [low] [SUSPECTED] vbuild: an edge's bindings cannot see the edge's earlier bindings
`manifest.cpp:444-448` evaluates each binding in the enclosing scope (`*scope`), filling `edge_scope` only for the
paths.  ninja evaluates them in the edge's own environment, in order, so `x = a` then `y = $x.b` gives `a.b`; here
`$x` is the file's.  Settle against ninja's manual ("build statements ... variables").  Fix: evaluate in
`*edge_scope`.

### [low] [SUSPECTED] vbuild scanner: raw string literals, same-second cache
`scan.cpp:38-76` `stripped` knows `"` and `'` but not `R"delim( ... )delim"`: a raw string holding `"` flips the
quote state for the rest of the line, and one holding `//` or `/*` drops following text, so identifiers and
`#define` lines after it can be missed - the unsafe direction for "does this source redefine something the prefix
tests".  `:319-323` the system-header cache is fresh when no header is newer than it by whole seconds (`<=`), so a
header written in the cache's second is not seen.  Fix: lex with the real lexer (`frontend/lex`), which the tool
links anyway; compare nanoseconds.

### [low] [CONFIRMED] Smaller
- `cmdline.cpp:1977`: the `-ftemplate-depth` error goes to `dprintf(2, ...)`, not `job->errfd`.
- `link.cpp:137`: `std::isspace` without `<cctype>`; `:114` and `user_library:88` index `[0]` of possibly empty
  strings (`-l` with an empty name from `-Wl,-l,`): reads the terminator, harmless.
- `manifest.cpp:362`: pool `depth` through `atoi`, no error for a non-number or a negative.
- vbuild `build.cpp:1030-1034` `record()`: a depfile that cannot be read is recorded as no dependencies (close to
  KNOWN R24-48: wrong "done" state after a failure; vbuild has no registered test).
- `LogEntry::mtime` is written (`build.cpp:1037`, `:472`) and parsed (`:450`) and never compared.
- SUSPECTED: `-ofoo` and `-MFfoo` (joined) are not parsed (`cmdline.cpp:899,972` are `Separate` only).
- SUSPECTED: `cmdline.cpp:748-752` `job->hosted = 0` for any `--target` except x86_64-linux-gnu on an x86-64 Linux
  host (`#if defined(__x86_64__) && defined(__linux__)`): the host's own triple spelled out on arm64 Linux loses the
  system directories.
- SUSPECTED: `target-a64.cpp:610` `-mcpu=native` means LSE on ("native here is an Apple core") on any arm64 Linux
  host, including cores without LSE.

---

# Part 2: vtest, the build files, scripts and packages

(Same streams; findings numbered by section.  Appended as read.)

## DUPLICATION (vtest, build)

### [medium] [CONFIRMED] vtest has three case models and bridges each into the next
- `Collected`/`Case` (`collect.cpp`: `case_add`, `native_case_add`, `table_case_add`; run by `suite.cpp`
  `suite_main`, 747 lines: build stage, shards, verdicts, JUnit).
- `CheckCases` + `check_run` (`check.cpp:208-389`): a judge function per case, pool or forked children.
- `Collector`/`Test`/`Instance` + fixtures (`collector.cpp`, `fixture.cpp`), which is turned into the first
  (`collector_cases`, `collector.cpp:665-830`) or the second (`collector_run`, `:551-628`;
  `collector_run_cases:536-549` turns the second into the third and back), and `case_add` registers every legacy case
  in a `Collector` too (`collect.cpp:20-26,50`).
Besides these: `named-run.cpp` (plans of steps), `test-list.cpp` (`vtest --tests`, the ctest stand-in),
`vtest --check` (`source-check.h`), `msvc-run.cpp`.  Harm: selection, replay, xfail, timeouts and the archive are
each implemented per model (below), and a probe option is copied field by field twice (`collector.cpp:127-147` and
`:771-801`: 15 assignments each; a new `ProbeSpec` field needs three edits).  Smallest fix: make `Collected` a
producer of `Instance`s with a recipe and delete `collector_run_cases`; one struct copy for the probe.

### [medium] [CONFIRMED] The in-process program runner exists twice
`vtest.cpp:715-782` and `macho-run.cpp:60-108`: `ExitHandler`, `vtest_atexit`, `vtest_cxa_atexit`, `vtest_exit`,
the six-row `overrides` table, `symbol_resolve`, then `signals_install` and `stdio_repair` (`vtest.cpp:1067,1397`;
`macho-run.cpp:353,328`), and an image loader each (`image_load` 214 lines, `image_map` ~200).  They already differ:
the ELF one runs the image's fini array before `fflush` (`vtest.cpp:747-751`), the Mach-O one does not.
`vtest.cpp` also has three `run_main` (`:1405`, `:1526`, `:1649`), one per host.  Fix: one `program-exit.cpp` with
the shims and a per-format loader behind it.

### [low] [CONFIRMED] The replay file is read by three functions, one of them once per case
`check.cpp:219-244`, `collector.cpp:577-588`, `collect.cpp:781-794` (`case_selected`: reads and splits the file for
every case name: cases x file size).  A line that names no case is ignored without a message, so a replay of a
renamed case runs fewer cases and passes.  Fix: read once into `Options`, report unknown ids.

### [medium] [CONFIRMED] Every test is registered twice: ctest's list and CI's list
`src/tests.cmake` (109 `vcc_add_test`/`vtest_suite`) and `src/ci-tests.cmake` (123 `ci_test` shell lines, "one test
per step of the old .github/ci/premerge.sh"): `eh-lsda` at `tests.cmake:250` and `ci-tests.cmake:60`,
`vlink-msvc-cmdline` at `:335` and `:61`, and so on, with different levels and flags spelled in each.  A suite
added to one is not run by the other.  Fix: CI runs `ctest -L <job>`; `ci-tests.cmake` keeps only what needs a shell.

### [low] [CONFIRMED] Build-file repeats
- `cmake/tools.cmake:23-24`: the 13 suites Windows lacks, once as a list and once as a regex.
- `port/task.cpp` and `common/fail.cpp` compiled a second time for `task-test` (`tools.cmake:120-121`).
- `sources.cmake:61-63,73`: the 11 files of `cxxlower` named by hand, then subtracted from the glob; both groups
  get the same flags, so the split buys nothing visible (SUSPECTED: settle by diffing the two targets' flags).
- `sources.cmake:40-42`: `replay.cpp` removed from the glob and appended again.

## ARCHITECTURE (vtest, build)

### [high] [CONFIRMED] Known-failure lists, skip tables and baselines in the tree (house rule: none)
Every file found (`git ls-files`, by name), with lines and reader:

| File | Lines | What | Reader |
|---|---|---|---|
| `src/scripts/cxx-lint-baseline.json` | 1,459 | clang-tidy counts per check and file | `check-lint.cpp:135` (pre-commit) |
| `src/test/gcc-dg/skip.tsv` | 615 | 578 `drop`, 36 `xfail` | `collect.cpp:390` `skip_table_read` |
| `src/test/cxx/sema/clang-failures.txt` | 170 | known failures | `suite-cxx-sema.cpp`, `sema-claims.cpp` |
| `src/test/cxx/sema/known-differences.txt` | 111 | exception rows | `suite-cxx-sema.cpp`, `suite-sema2.cpp` |
| `src/test/gcc-torture/skip.tsv` | 87 | 86 `drop` | `suite-gcc.cpp` |
| `src/test/cxx/parse/known-differences.txt` | 57 | exception rows | `scripts/cxx-parse.py` only |
| `src/test/tcc-tests2/skip.tsv` | 39 | 38 `drop` | `suite-tcc.cpp` |
| `src/test/cxx/lex/known-differences.txt` | 38 | exception rows | `scripts/cxx-pp.py` only |
| `src/test/inline/skip.tsv` | 27 | 25 `drop`, 1 `xfail` | skip table |
| `src/test/builtins/consistency-failures.txt` | 25 | known failures | `suite-builtin-consistency.cpp` |
| `src/scripts/cxx-mangle.passing` | 19 | passing list | NONE (its script `cxx-mangle.py` is gone): dead |
| `src/test/gcc-dg/skip-aarch64.tsv` | 18 | per-target rows (`unlist`) | skip table |
| `src/test/cxx/run/xfail-aarch64.tsv` | 13 | xfail overrides | `suite-cxx-run.cpp` |
| `src/test/gcc-execute/skip.tsv` (+`-aarch64` 4) | 10 | 9 `drop` | `suite-gcc-execute.cpp` |
| `src/test/tcc-tests2/skip-aarch64.tsv`, `gcc-torture/skip-aarch64.tsv`, `alias/skip.tsv` | 3, 2, 1 | | skip table |
| `src/scripts/cxx-syntax-audit.baseline` | 2 | header only (empty) | `check-syntax-audit.cpp:330` |
| `src/scripts/cxx-spec-anchors.baseline` | 1 | header only (empty) | `check-anchors.cpp:464` |
| `src/scripts/type-names.baseline` | 0 | empty | `check-names.cpp:299` |
| `src/test/cxx/parse/spec-annotations.tsv` | 940 | needs/status per example (part annotation, part status) | `check-gen-parse-examples.cpp` |

In test sources: `cxx-run-xfail` in 17 files of `src/test/cxx`, `xfail` in 35 files of `test/vcc`, `test/diag`,
`test/abi`, `//% ... xfail` rows in 22 files; in code `Test::xfail` (`collector.cpp:243`) and `Case::xfail`.
Three baselines are empty and their readers (`baseline_read`, `--bless` writers in three checks) can go today;
`cxx-mangle.passing` has no reader.  `drop` rows are not failures by name, but 736 of them are "the test does not
run here" with a reason string and no check that the reason still holds: a dropped test that would pass is never
noticed (an `xfail` at least turns into XPASS, `suite.cpp:1691`).  Smallest steps: delete the four dead files and
their readers; turn `drop` rows into directives the suite can verify (a missing feature probe) or into `xfail`.

### [medium] [CONFIRMED] Lint scopes and allow lists that are narrower or wider than the rule
- `check-conditional-operator.cpp:18-19`: "no `?:`" is checked in `src/frontend/cplusplus/` and its include
  directory only; the rule is tree-wide, and the driver (`predef.cpp`, `job.cpp:567-674`), vbuild (`scan.cpp:44,66,
  216,235,257`) and vtest use it freely.  Not a baseline, a scope.
- `check-std-headers.cpp:18-22`: the allowlist has 15 headers (`optional`, `source_location`, `ranges`,
  `string_view` beyond AGENTS.md's 11; `<variant>`, which the user allowed, is not in it); `:27-30` exempts
  `src/bin/vbuild/` and `src/bin/virprove/` whole (above).
- `check-host.cpp:26-35` `skipped`: three single C front-end files (`keywords.h`, `token.cpp`,
  `declaration-specifiers.cpp`) by name: exception rows in code.
- `check-names.cpp:333-336` `nullptr_allowed`: three headers by name (containers; AGENTS.md says so) - a stated rule.
- `check-lint.cpp:363`: runs clang-tidy against the 1,459-line baseline (pre-commit only, per
  PLAN-no-clang-in-tests N2).

### [medium] [CONFIRMED] Tests that still run clang or LLVM tools from the CI list
- `ci-tests.cmake:61` and `tests.cmake:335` `vlink-msvc-cmdline`: `suite-vlink-msvc-cmdline.cpp:548,609` assembles
  its objects with `clang` and `llvm-ar` (and `lld-link` when there).  Not in PLAN-no-clang-in-tests.md's table.
  Without the tools the suite drops every case and `check_run` returns 5, so it fails, it does not pass silently.
- `ci-tests.cmake:66` `clang-builtin-reader-check` (`cmake/generated-builtins.cmake:50`, a Python script and a tool
  that links clang).
- `ci-tests.cmake:74` `cxx-mangle-clang` fetches LLVM's tests (recorded answers; no clang run - by its text, not
  checked further).
- `suite-llvm-test-suite.cpp:181-187` links with `clang`/`clang++` (opt-in, `tests.cmake:458-462`).
- `suite-eh-lsda.cpp:823` and `sema-claims.cpp` run clang only for `--snapshot` (developer command): fine.
- KNOWN (N5): `llvm-dwarfdump`, `ld.lld`, `llvm-nm`, `llvm-objdump` in eight suites.
- Python in CI against "no script harnesses": `ci-tests.cmake:29,126` (`test-vcc-ctests.py`), `:154`
  (`vlink-macho.py`), macOS's `vcc-ctests.py`.

### [medium] [CONFIRMED] vbuild is built and tested by nothing
`cmake/vbuild-vccrt.cmake:4` `EXCLUDE_FROM_ALL`, not in the `vcc` target (`CMakeLists.txt:116`), no workflow, no
`ci_test`, no `vcc_add_test` names it (only a preset, `CMakePresets.json:17,91`); it compiles with its own flags
(`-std=c++23 -O2 -g -Wall -Wextra`, `:11`) against objects built with vcc's.  "No registered test" is KNOWN
(TODO R24-48, PLAN-build State); that no CI job even compiles it is the addition: a change to `driver.h` breaks it
unseen.  Fix: add `vbuild` to the `vcc` target on Linux; register the generated-project test PLAN-build names.

### [low] [CONFIRMED] Stale build-file text and options nobody sets
- "the Makefile" (`CMakeLists.txt:28,59,65`, `sources.cmake:52`, `tools.cmake:2` "make vcc", `modules.cmake`
  "`make compile-commands`"): there is no Makefile.  `sources.cmake:1` and `scripts/msvc-cmake.ps1:1` name
  `src/msvc.cmake`, which does not exist (SUSPECTED: `msvc-cmake.ps1`/`.sh`/`msvc-self.ps1` are dead; the workflow
  uses `msvc-self.py`).
- `CMakeLists.txt:10-12` lists target `vcc-cxx-check`; AGENTS.md calls it `cplusplus-check`; AGENTS.md's
  `--no-unity`/`VCC_UNITY` no longer exists (modules are "each compiled alone", `modules.cmake:2`).
- Options no preset, workflow or script sets (rg): `VCC_EXTRA_WARNINGS`, `VCC_LEX_SCALAR`, `VCC_PGO`, `VCCRT_CC`,
  `VCCRT_AR`, `VCC_CCACHE`, `VCC_WIN64` (default OFF with the comment "Windows is switched off since 2026-12-03",
  `vbuild-vccrt.cmake:16-18`, while the tree has live Windows jobs: `msvc.yml`, `windows.yml`, `win64.yml`).
- `driver/declaration-cache.cpp` is compiled in the `pp_files` group, not the driver module (`sources.cmake:32,44`):
  the build already treats it as front-end code (ARCHITECTURE, part 1).

### `bench/` harnesses AGENTS.md lists, sampled (asked for: fifteen; twenty checked)
There is no `bench/` and no `ci/`.  Of twenty names from AGENTS.md's "Build and test": gone entirely (16):
`vccbuild.py`, `cxx-sema.py`, `cxx-run.py`, `vbench.py`, `vir-test.py`, `vcc-driver.py`, `vccd-test.py`,
`vcc-diag.py`, `quality.py`, `std-headers.py`, `cxx-lint.py`, `vbuild-test.py`, `vcc-stress.py`, `cxx-fe-bench.py`,
`vcc-same.py`, `ci/premerge.sh`.  Still there under `src/scripts/` (4): `vcc-ctests.py` (CI: macOS and musl),
`fetch-testsuites.sh` (CI), `vcc-diff.py` and `vcc-sema.py` (referenced only by each other and
`scripts/env/linux/run.sh`; they are what the driver's `tokcmp.cpp` options serve).  Most of the gone ones are vtest
suites now (`vtest cxx-run`, `vtest --check std-headers`, ...); the performance gate (`vbench.py gate`), the
quality numbers (`quality.py`) and the front-end instruction gate (`cxx-fe-bench.py`) have no successor I found
(SUSPECTED: settle by `vtest --help` and `named-run` plans).

### `src/scripts/`, `src/tools/`, `packages/` (asked for: what is there, is it referenced)
- `src/scripts/` (38 entries).  Referenced by CI or the build: `fetch-testsuites.sh`, `vcc-ctests.py` (+
  `ctests_lib.py`), `test-vcc-ctests.py`, `vlink-macho.py`, `vcc-builtins.py`, `msvc-self.py`, the `msvc-*.ps1` the
  msvc workflow names, `msvc-header-links.sh`, `msvc-libcxx-headers.sh`, `cmake` wrapper, `env/`.  By vtest's
  generators or snapshots: `clangdiag.py`, `cxx-sema-snapshot.py` (+ `cxx-parse.py`, `cxx-pp.py`), `cxx-spec.py`,
  `itanium-abi.py`.  By nothing I found: `boot-test.py` 128, `vcc-f80.sh` 9, `cxx-mangle-msvc.ps1` 56,
  `msvc-self.ps1` 14, `work_dir.py` 19 (SUSPECTED imported by name), `cxx-mangle.passing`, `sema2-port.py` 746
  (only its own data file), `kbuild.py` (only `env/linux/run.sh`).
- `src/tools/` (21): `gen-*.py/.sh` generators and `clang-builtins/` (the reader that links clang).  AGENTS.md's
  `gen-diagids.py`, `gen-syntax-views.py`, `retarget-paths.py`, `refactor/` are not there (the first two are
  `vtest --check gen-*` now: `check-gen-diagids.cpp` 1019, `check-gen-syntax-views.cpp` 2059).
- `packages/` (25 files): `vcpkg.json`, `vcpkg-configuration.json`, `vcc-toolchain.cmake` 9, `tests.cmake` 70,
  `triplets/`, `tests/` (zlib, png, lzma, sqlite3 smoke programs, `check-output.cmake`), `ports/`
  (nlohmann-json-tests, openttd, postgresql, qemu, skia, stockfish, v8).  Referenced: `src/tests.cmake:450` includes
  `packages/tests.cmake` (label `packages`), and seven docs.  Not in any workflow (rg `packages/` in `.github`: none).

### God files and functions (vtest and the other tools)
`suite.cpp` `suite_main` 947-1694 (747 lines), `check-spec-refs.cpp` `run_refs` 974-1747 (773), `virtest.cpp`
`virtest_selftest` 128-537 (409) and `run_to` 1643-2013 (370), `suite.cpp` `all_main` 585-944 (359),
`viralloc.cpp` `main` 543-854 (311), `suite-cxx-sema.cpp` `judge_sema` 1127-1394 (267), `vtest.cpp`
`test_build_one` 359-576 (217) and `image_load` 801-1015 (214), `test-list.cpp` `test_list_main` 554-764 (210),
`virprove/translate.cpp` `Translator::value_translate` 1282-1486 (204), `vtest.cpp` `main` 1789-1968 (179),
`cli.cpp` `cli_translate` 492-664 (172).

## OWNERSHIP (vtest)

### [low] [CONFIRMED] `collector_run` keeps its run in file-scope objects
`collector.cpp:497-498` `Run run; CheckCases cases;` and `:526` `carried_skips`: a second `collector_run` in one
process appends to the first's instances and names.  Today one suite per process; `vtest all` forks.  Make them
locals.

### [low] [CONFIRMED] In-process compiles inherit whatever the last job left on the thread
vtest is the process that runs the most jobs per thread (`check.cpp:442`, `vtest.cpp:190,458`, `snapshot.cpp:171`),
always with `direct_output = true`: every failed compile there leaks the output fd (part 1, OWNERSHIP) and, for a
prefix case, four job regions.  `check.cpp:423` keeps two scratch files per thread for the life of the process
(deliberate, commented).  This is the place to add a check: count open fds and pool regions before and after a
suite (`suite-probe-leak.cpp` exists, 47 lines; not read).

### [low] [CONFIRMED] vtest allocates and never frees, by design
`collect.cpp:23-24` placement-new `Collector` "never freed", `collector.cpp:321` `Test` "never freed", every
`text_format` in `collector.cpp:403-412` (an id built by five formats, four leaked).  Fine for a test runner; it
makes ASan leak checks of vtest itself unusable, which is why `detect_leaks=0` is the standing advice.

## PERF (vtest)

### [low] [CONFIRMED] Quadratic collection
`Collector::test` (`collector.cpp:318-320`) compares a new test's name with every earlier one; `case_add` calls it
per case; `collector_run:593` and `collector_cases:681` scan all tests per instance.  n = cases: `cxx-run` 3,759
(14 M `strcmp`, nothing), the 20,000-case `noop` suite 400 M (seconds).  The id set at `:35-64` is already a hash;
use one for tests.  `skip_find` (`collect.cpp:430`) is linear per case over up to 615 rows.

### [low] [CONFIRMED] `check.cpp:138` spins on an `atomic_flag` to record a verdict
A busy wait across file writes (`run_record_result`) with `-j N` threads.  Use the pool's lock.

## MEMORY (vtest)
Nothing beyond "never frees" above; not measured.

## BUGS (vtest, build)

### [medium] [CONFIRMED] `check.h` promises that UNSUPPORTED fails the run; the code passes it
`check.h:24`: "An unsupported case still counts in the summary's failures".  `check.cpp:332-336` counts it as
`skipped` ("a skip, as pytest's, not a failure") and `:388` returns `failed != 0 || not_run != 0 || !archived`.  A
suite whose every case answers `unsupported("needs X")` (a tool missing from the CI image, a host without a
feature) exits 0.  This is the "passes on failure" shape: the judge-level twin of a dropped case.  Fix: decide
which is meant; if the code, at least exit non-zero when nothing passed.

### [medium] [CONFIRMED] An `xfail` without a stage covers crashes and timeouts
`suite.cpp:60-65` `xfail_covers`: with no declared stage every stage but `lost` is covered, so an expected wrong
output that turns into a compiler crash (`signal`) or a hang (`timeout`) stays XFAIL.  36 + 1 skip-table rows and
the `cxx-run-xfail` files are of this kind unless they say `xfail@stage`.  Fix: default to the stage the row was
written for (require `xfail@STAGE`).

### [low] [CONFIRMED] `compile_capture` cuts a command line at 62 words without a message
`check.cpp:435-439`: `std::array<char *, 64> av`, `n < 62`: a case with more flags compiles with the tail (often
the source file) missing, and the judge sees some other error.  Fix: size from `argc`.

### [low] [CONFIRMED] Smaller
- `collect.cpp:802-804`: only the first `-k` filter is used (`o.filters.v[0]`).
- `collect.cpp:534-537`: `VCC_TIMEOUT_SCALE` through `atoi`; `vcc-timeout: x` gives 0 (no timeout).
- `collect.cpp:548-560` `work_directory` knows the string `/.claude/worktrees/` to find the main checkout's
  `work/`: a tool's layout hard-coded in the runner.
- `collect.cpp:89-90` `directive_text` looks back at most 200 bytes for the comment's opening: a directive deeper
  in a long comment is ignored without a message.
- `check.cpp:79-118` `crash_handler` allocates and writes JSON from a signal handler (best effort; says so).
- `tools.cmake:12-13`: `file(GLOB ... check*.cpp)` also matches `check.cpp` and `check-forked-*.cpp`; the second
  is filtered, the first is then listed again by name at `:18` (SUSPECTED duplicate source in one target; CMake
  de-duplicates, harmless).
