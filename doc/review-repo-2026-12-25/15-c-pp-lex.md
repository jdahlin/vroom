# frontend/c, frontend/pp, frontend/lex, diag — review notes

Tree: commit 1a884b98a4, read only.  Module size: `src/frontend/c` 50.3k lines (69 files), `src/frontend/pp` 26.0k (of which 11.1k generated `ppdata*.inc`), `src/frontend/lex` 3.0k, `src/diag` 8.5k (4.2k generated), headers `src/include/frontend/{c,pp,lex}` + `ast.h`, `builtin-fold.*` 6.0k.

## Coverage
- **Read in full**: `frontend/c/cc-internal.h` (1388), `include/frontend/c/ccint.h` (658), `include/frontend/c/cc.h` (740), `include/frontend/ast.h` (222), `frontend/c/translation-unit.cpp` (555), `frontend/pp/pp-internal.h` (1222), `frontend/pp/translation-unit.cpp` (791), `frontend/pp/header-cache-key.cpp` (196).
- **Read in large part** (the functions named in the findings and what they call): `frontend/pp/include.cpp` (60-480, 505-672, 800-835 of 1045), `frontend/pp/file.cpp` (1-232 of 301), `frontend/pp/macro.cpp` (20-160, 300-345 of 450), `frontend/pp/dircache.cpp` (100-183), `frontend/lex/lex.cpp` (the token cache's allocator and the file conversions: 1905-2072, 2296-2540 of 2743), `include/frontend/lex/lex.h` (20-150), `frontend/c/builtin-body.cpp` (120-275 of 762), `frontend/c/constant-eval.cpp` (285-345 and every use of `constant_eval_path`), `frontend/c/expression-parse.cpp` (655-850), `frontend/c/builtins-registry.cpp` (1-60, 1736-1891 of 1891), `frontend/c/recovery.cpp`/`report.cpp` (the jump and fatal paths), `frontend/c/ast-builder.cpp` (1-110), `frontend/pp/builtin.cpp` (205-358), `frontend/pp/source-map.cpp` (1-55), `src/cmake/generated-builtins.cmake`, `src/driver/declaration-cache.cpp` (545-575, the options key), `include/port/job-regions.h` (1-140).
- **Sampled by grep only** (function lists, state, guards, `.inc` users): every other file of `frontend/c`, `frontend/pp`, `diag`; the function-length table below is from an awk scan of all of them.
- **Not read**: `frontend/c/replay.cpp` (4367) and `declaration-coverage.cpp` (KNOWN, `TODO.md:257`), `frontend/pp/expand.cpp` beyond 20-60, `ifexpr.cpp`, `directive.cpp`, `embed.cpp`, `text-output.cpp`, `macro-backtrace.cpp`, `header-cache-{record,serve,publish,validate,store}.cpp` and `header-cache-internal.h` beyond its limits and `HeaderCacheLevel`; the lexer's SIMD half (`lex.cpp` 1-1883, `x86-simd.S`) and its cache entry code (2127-2250, 2546-2743, which the earlier reviewer read); all of `src/diag/*.cpp` bodies; `frontend/c` semantic files (`expression.cpp`, `declaration*.cpp`, `initializer.cpp`, `statement.cpp`, `attribute.cpp`, `format-check.cpp`, `uninitialized.cpp`, `object-representation.cpp`, `bitint*.cpp`, `builtins-*.cpp` apart from the lines cited); the generated tables' contents; `include/frontend/builtin-fold.h` beyond its includes.  Nothing was built or run.

## State of the module
The C front end is a finished, one-pass parser+sema in the style of a C program moved into `namespace cc`: one 120 KB `cc::Context` with about 150 fields, 22 job regions of fixed virtual size (24 GB together), 32-bit indices everywhere, and compact records (node 24 bytes, type 32).  It is also the C++ and Rust front ends' AST container (`ast-builder.cpp`), which is where its seams show: C++-only fields in `Sym`, `Field`, `Tag` and `Attrs`, two "made by another front end" flags, and a `longjmp` target that only C's entry arms.  The preprocessor is one path for C, C++ and assembler (26 tests of `options->cxx`, C++ tokens composed on top in `cxx-token.cpp`), fast by design (skeleton per file, id-indexed macro table, header cache), and built on process-wide immortal memory: a 16 GB shared region, a fixed 65536-slot key table, a per-thread lexer arena, none of which shrinks, evicts or revalidates.  That is right for a one-shot compiler and for the kernel build it was made for; in the long-lived processes the project now aims at (`v++ --batch`, vbuild's in-process compiles) the per-TU immortal allocations and the fixed tables are the module's main risk, with the never-advancing cache epoch on top.  Failure handling uses four `longjmp` targets (`c->rec`, `c->bail`, pp's `fatal_jump`, the job's `job_jb`); cleanup across them is by convention and has gaps.

## DUPLICATION

### [medium] [CONFIRMED] `Sym` and `UnitSymbol` are the same record twice, and a C++ unit pays for both
`src/include/frontend/c/cc.h:322` (`Sym`, 104 bytes) and `:362` (`UnitSymbol`, about 80): `ast-builder.cpp:40-72` copies every symbol field by field into the second table before code generation ("the back end reads a C++ unit's symbols here and never in c->syms").  For a C++ unit every symbol exists as both, and `Sym` carries what only the builder uses (`raw`, `definition`: 24 bytes that C never sets).  Smallest fix: let the back end read one of them — `UnitSymbol` for every front end (C fills it in `symbol_new`), and drop `raw`/`definition` from `Sym`; or make `usyms` the only table a builder context allocates.

### [low] [CONFIRMED] Two flags for "this context was made by the AST builder"
`src/include/frontend/c/ccint.h:122` (`from_ast_builder`) and `:186` (`built`), both set in `ast-builder.cpp:28-29`.  Readers must know which one a check wants.  Fix: one field; if `built` really means "no source locations", name it that.

### [low] [CONFIRMED] `path_try` and `main_file_convert` repeat the same four-step file conversion chain
`src/frontend/pp/include.cpp:109-123` and `src/frontend/pp/translation-unit.cpp:141-152` (and a third, partial copy at `:136-137` for `<built-in>`): trigraphs, C89 comments, digraphs, digit separators, in the same order with the same conditions.  A fifth conversion must be added in three places; `text_file_lex` already applies only one of the four.  Fix: one `pp::file_convert(const Opts *, const lex::File *)`, which is also where the memoization of the OWNERSHIP finding below belongs.

### [low] [SUSPECTED] Three places know how a C++ preprocessing token is formed
`src/frontend/lex/lex.cpp` (the shared lexer), `src/frontend/pp/cxx-token.cpp` (502 lines: `<=>`, `.*`, `->*`, ud-suffixes, pasted literals, glued on from adjacent C tokens) and `src/frontend/cplusplus/lexer/` (10.7k lines, a clause-by-clause lexer: `pp-number.cpp`, `user-defined-literal.cpp`, `operator-or-punctuator.cpp`, ...).  Which of the two C++ ones the compiler runs today was not traced (the other reviewer's module); if the front end now reads `pp::cxx_token_next`, most of `cplusplus/lexer` duplicates rules that `lex.cpp` + `cxx-token.cpp` own.  Settle by listing the callers of `cplusplus/lexer`'s entry points.

### KNOWN `include/frontend/library-builtins.inc` and `frontend/c/builtin-sema.inc` (+ `src/tools/gen-builtin-sema.py`) have no includer and name enumerators that no longer exist — `TODO.md:300`.

### Note (no finding): constant folding
The C evaluator goes through `include/frontend/c/constant-operations.h` → `common/constant-arithmetic.h` for integer and float operators (`constant-eval.cpp`, 8 call sites), and `bitint.cpp` uses `common/bigint.h`.  What stays private: the preprocessor's `#if` arithmetic (`pp/ifexpr.cpp:389-610`, its own 64-bit `IfValue` operators with the same overflow and shift rules) and `expression_overflow_warn`'s own add/sub/mul (`expression-warnings.cpp:493-500`).  Small; `ifexpr.cpp` could take `common::integer_*` for the 14 operators.

## ARCHITECTURE

### Largest files and functions
| lines | file |
|---|---|
| 4367 | `frontend/c/replay.cpp` (off unless `VCC_DR=1`; KNOWN `TODO.md:257`) |
| 2743 | `frontend/lex/lex.cpp` (lexer, token cache, four file conversions, prefetch threads) |
| 1891 | `frontend/c/builtins-registry.cpp` |
| 1753 | `frontend/c/expression.cpp` |
| 1565 | `frontend/c/constant-eval.cpp` |
| 1498 | `frontend/c/statement.cpp` |
| 1425 | `frontend/c/ast-builder.cpp` |
| 1416 | `frontend/pp/expand.cpp` |
| 1410 | `frontend/c/uninitialized.cpp` |
| 1388 / 1222 | `cc-internal.h` / `pp-internal.h` |

| lines | function |
|---|---|
| 677 | `attribute_list_parse_slow` `frontend/c/attribute.cpp:472` |
| 673 | `rec_close` `frontend/c/replay.cpp:2317` |
| 636 | `format_check` `frontend/c/format-check.cpp:579` |
| 598 | `tokenize_mode` `frontend/lex/lex.cpp:1283` |
| 564 | `declaration_specifiers_parse` `frontend/c/declaration-specifiers.cpp:676` |
| 531 | `constant_eval` `frontend/c/constant-eval.cpp:995` |
| 501 | `declaration_parse` `frontend/c/declaration.cpp:652` |
| 451 | `builtin_call_build` `frontend/c/builtins-call.cpp:217` |
| 434 | `statement_parse` `frontend/c/statement.cpp:1062` |
| 408 | `uninitialized_statement` `frontend/c/uninitialized.cpp:669` |
| 374 | `call` `frontend/c/call.cpp:65` |
| 341 | `declaration_bind` `frontend/c/declaration.cpp:199` |
| 329 | `builtin_fold` `frontend/c/builtins-fold.cpp:128` |
| 278 | `builtin_macro_expand` `frontend/pp/builtin.cpp:377` |
| 270 | `translation_unit_init` `frontend/c/translation-unit.cpp:54` |
| 251 | `directive_run` `frontend/pp/directive.cpp:660` |
| 244 | `header_cache_entry_publish` `frontend/pp/header-cache-publish.cpp:282` |

`cc::Context` (`ccint.h:98-344`) is the god record: about 150 fields, parser cursor, diagnostics context (`cv_*`, `dms`, `dfx`, `miss_loc`), -Wuninitialized scratch (`uv[64]`), pragma stacks, lazy bodies, replay, exception symbols for C++, the builder's callbacks.  `pp::Context` (`pp-internal.h:399-556`) likewise holds the macro table, the diagnostics engine's whole state (20 `diagnostic_*` fields that `src/diag` owns), `-E` printer state and the header cache's recorder.

### [medium] [CONFIRMED] A new C builtin is added in six to nine places, and the file that says where is wrong
The places, as the tree is: (1) the id in `include/frontend/c/ccint.h:349-547` (`CcBuiltin*`, 180 enumerators, `uint8_t id` in `cc::Builtin` so at most 255); (2) its row: a hand row in `frontend/c/builtins-registry.cpp:35-` or a generated one (`frontend/c/target-builtins.inc`, `frontend/x86-instructions.inc`, `frontend/stdc-builtins.inc`, `frontend/integer-builtins.inc` from `tools/gen-builtin-registrations.py`, which itself reads `builtins-registry.cpp` and `builtin-fold.inc` as inputs: `cmake/generated-builtins.cmake:44-46`); (3) typing in `frontend/c/builtins-call.cpp` (77 `case cc::CcBuiltin*`) or `builtins-atomic.cpp` (26); (4) folding in `frontend/c/builtins-fold.cpp` (124 cases) and (5) its row in `include/frontend/builtin-fold.inc` (what `__has_constexpr_builtin` and the C++ evaluators read); (6) code in `codegen/walk/expression.cpp` (142 cases) and (7) `codegen/expression-effects.cpp` (12); (8) `builtin_is_pure`; (9) for a body builtin, `builtin-body.cpp`'s bindings; plus the exception list in `builtin_is_known` (`builtins-registry.cpp:1736-1745`, six names answered "not known" by `strcmp`).  The C++ side's two more tables are known.  `builtins-registry.cpp:1` still documents the route as "its BI_ id in ccint.h, its row in builtin-table.c, its typing in builtin-call.c, its folding in builtin-fold.c, ... gen_builtin in arch/a64/codegen/builtin.cpp, wk_builtin in codegen/walk/expr.c": none of those files or functions exist.  Smallest fix: correct that comment into the list above; the real fix is one row per builtin carrying its typing class, fold operation, purity and effects, with the three big switches indexed by a property instead of by id.

### [medium] [CONFIRMED] The C front end's own failure path is armed only for C; builder contexts `longjmp` through an unset `jmp_buf`
`src/frontend/c/recovery.cpp:9-14`: `recovery_jump` jumps to `c->rec` or else `longjmp(c->bail, 1)`.  `c->bail` is set by `setjmp` in `translation_unit_run` (`translation-unit.cpp:456`) and, for the C++/Rust builder, only inside `ast_builder_emit` (`ast-builder.cpp:76`).  Everything the builder calls before that — `type_*`, `symbol_new`, `heap_allocate` ("front-end heap full", `translation-unit.cpp:42`), `scope_open` ("scopes nested too deeply", `scope.cpp:25`), `builtin-body.cpp`'s `body_parse` (which sets `c->rec = nullptr` at `:213` and parses C text: any parse error there is `report_fatal`), the `bitint.cpp` "out of memory" fatals — reaches `longjmp` on a `jmp_buf` that `translation_unit_init` zeroed, and after `ast_builder_emit` has returned on one that names a dead frame.  That is undefined behaviour where the house rule wants `vjob_fail`.  Smallest fix: in `recovery_jump`, `if (c->from_ast_builder) common::job_fail(...)` (the diagnostic is already reported); better, remove `c->bail` and let the no-recovery case be `job_fail` for C as well, which leaves three jump targets instead of four.

### [low] [CONFIRMED] A project name decides code generation: `-D__KERNEL__` sets `vcc_kernel`
`src/driver/cmdline.cpp:408-409` (the define's spelling is sniffed), `include/frontend/c/cc.h:651`, read at `src/codegen/walk/expression.cpp:3677`: with it a call to an `error()`-attributed function that folding did not remove is dropped instead of being an error.  One project's macro name changes what every program defining it compiles to (house rule: no hard-coding for one project).  Fix: keep `-fvcc-kernel` as the only switch and have the kernel build pass it.

### [low] [CONFIRMED] C++ debug and exception data live in C's declaration-attribute record
`src/include/frontend/ast.h:69-130`: `Attrs` is 208 bytes (24 of `X86Features`, 31 words, 26 flag bytes) and ends in `debug_name`, `debug_kind`, `debug_scope`, `debug_type`, `debug_class`, `debug_owner`, `emit_owner`, with `catch_list`/`catch_count`/`comdat` further up.  A C++ symbol that needs only a `-g` name gets a whole 208-byte attribute record; C pays 40 bytes per record for fields it never sets; `Field` (56 bytes, `cc.h:139`) and `Tag` (88, `cc.h:187`) carry `debug_*` the same way.  Fix: a side table keyed by symbol/tag index that only a builder context allocates.

### [low] [CONFIRMED] Dead or orphaned pieces
- `lex::File::fixdep` (`include/frontend/lex/lex.h:128`, "utils/fixdep.cpp's CONFIG_ names"): no reader or writer in `src/`; `src/utils/` is gone.  8 bytes per cached file and a false comment.
- `lex::cache_flush` (`lex.cpp:2540`): no caller (part of the KNOWN epoch finding).
- `pp_open`'s resets "the region may be a previous TU's" (`pp/translation-unit.cpp:164-171`): the context region is released with `sizeof(pp::Context)` (`:525`) and a busy one is mapped afresh, so it is always zero; the five stores are leftovers that suggest the opposite.
- Test hooks in the product path: two `getenv` per C TU (`VCC_TEST_DELAYED_BUG`, `VCC_TEST_VBUG`, `frontend/c/translation-unit.cpp:446-451`) and one per `pp_open` (`VCC_TRACK_DIAG`, `pp/translation-unit.cpp:173`); 23 `getenv` sites in the module, several per TU, against "nothing is read from the environment".  Read them once (`port::once`) or make them driver options.
- Comments throughout `cc-internal.h`/`pp-internal.h` name files and functions by their pre-rename spellings (`tu.c`, `diag.c`, `decl.c`, `cc_translation_unit_run`, `pp_header_cache_entry_apply`, `lex_file_get`): about one section header in two points at a name that `rg` does not find.

### [low] [CONFIRMED] `AGENTS.md` against the tree (this module's part)
`src/tools/gen-diagids.py` does not exist (`diag/diagnostic-ids.inc:1` says "generated by vtest --gen diagids"); `bench/` is not in the tree, so every `bench/*.py` command for the preprocessor and front end is stale; `src/frontend/c/builtins-registry.cpp` is not mentioned as an *input* of the generated builtin tables; the "C++ front end's phase 4" preprocessor is `frontend/pp` (`cxx-token.cpp`, `include/frontend/pp/cxx.h`), which the layout section does not say.

## OWNERSHIP

### KNOWN `cache_epoch` never advances (`src/frontend/lex/lex.cpp:2140`): token cache, directory cache, include answers never revalidated — already in the report.
### KNOWN A job that fails inside `pp_open` keeps its region set — `TODO.md:621`.
### KNOWN `replay.cpp`/`declaration-coverage.cpp`, 4,500 lines behind `VCC_DR=1` — `TODO.md:257`.

### [high] [CONFIRMED] Every TU adds immortal memory to the 16 GB shared preprocessor region, and nothing reclaims it
`src/frontend/pp/file.cpp:15-45`: `shared_allocate` is a process-wide bump pointer with no free; at 16 GB it is `job_fail_table_full` for every later job.  Per TU, unconditionally:
- the `<built-in>` text (predefines, `-D`, `-include`): `pp/translation-unit.cpp:120` copies it (`n + 129` bytes) "immortal (interned identifiers point into it)", every TU, with no lookup by content;
- its skeleton: `p->builtin_file` is a member of the per-TU context, so `skeleton_get` builds a new one in shared memory each time (`file.cpp:140-201`: `Skeleton` + 32 bytes per directive, i.e. per predefined macro);
- a main file from stdin (`translation-unit.cpp:93`), a `main_enter` text and each `<command line>` block (`:364`, `:390`);
- for **C++**, every macro defined outside a header site: `macro.cpp:325-335`, `shared = site || p->options->cxx` — C makes such macros canonical by content (`macro_canonical_get`), C++ "keeps its own ... and allocates them shared", so each C++ TU allocates a fresh `pp::Macro` plus body/parameter arrays for every predefine and every main-file `#define`.
With several hundred predefines that is of the order of 100-200 KB per TU that outlives the TU.  Harmless for one compile; in a process that compiles a project (vbuild in-process, `v++ --batch`, the 2,200-TU V8 build) it is a steady leak, and with the header cache's own share of the region (below) it brings the hard 16 GB failure nearer.  Smallest fix: intern the `<built-in>` text by hash (a build has a handful of distinct command lines) and keep its `lex::File`, tokens and skeleton with it, which also makes C++'s predefine macros per-site and therefore shared; route C++'s main-file macros through `macro_canonical_get` or the TU's `permanent_region`.

### [medium] [CONFIRMED] File conversions are not memoized: a converted header is a new immortal `lex::File` per lookup, invisible to every cache keyed by file
`src/frontend/pp/include.cpp:109-123` runs `file_trigraphs_replace`, `file_c89_convert`, `file_without_digraphs`, `file_digit_separators_join` on the result of *every* `path_try`; each allocates source copy, tokens and `File` from the lexer's per-thread arena (`lex.cpp:2303-2345`, `2393-2475`, `2489-2535`, `2060-2071`), which is never freed.  Nothing maps (file, mode) to the converted file, so:
- `-fno-digraphs`/strict C89 (`no_digraphs`): `file_without_digraphs` re-tokenizes unconditionally — every lookup of every header;
- C++14 and later, C23 (`pp::digit_separators`): every header that really contains a separator is copied and re-lexed per lookup; one that merely passes the prefilter (`lex.cpp:2402-2420`) leaks a source-sized buffer and returns the original (`:2423-2425` allocates before the second `if (!any) return f`); `file_c89_convert` does the same for every file containing `//` (`:2501`, returned at `:2521`);
- the new `File` has a null `pp` slot, so its skeleton is rebuilt in shared memory, its include guard is relearnt, and the header-cache key (`header_cache_key_get` hashes the `File` pointer, `header-cache-key.cpp:124`) never matches an earlier entry.
The process-wide include-answer table (`include.cpp:226-480`) hides this for lookups it serves, because an answer stores the converted `f`; it does not for absolute names, `from == nullptr`, `PP_HEADER_CACHE_NONE` (`:402-404`), a full table (`:441-443`) or a different includer directory (a different key yields a second converted copy of the same header).  Smallest fix: a per-`lex::File` chain of converted variants keyed by the four mode bits, set once with a CAS like `File::pp`; allocate the scratch copy after the decision to convert.

### [medium] [CONFIRMED] A failed C job leaks its `cc::Context` and what hangs off it; its region set waits for the same thread
`src/frontend/c/translation-unit.cpp:434` mallocs the context (about 120 KB: three 4096-pointer scope directories `ccint.h:234`, `smark[4096]`); `:384-387` and `:501-502` free `cases`, `pweak`, `utd`, `rtq`, `tyb` and the context on the normal return only.  A `job_fail`/`VBUG` longjmp to the driver (`src/driver/job.cpp:1247`) skips all of it.  The 22-region set is recovered lazily, at the next C TU of the *same thread* (`:62-66`); a thread that ends or never compiles C again keeps the set (and its resident pages, up to `VJOB_REGION_KEEP` per region) out of the pool — `job-regions.h:12` says batch mode starts threads per pass.  The preprocessor side is cleaned by the driver (`job.cpp:1269` calls `pp_close` after the jump).  Smallest fix: a `cc::translation_unit_abandon()` the driver calls on its failure path next to `pp_close`, releasing the thread's context pointer and region set; keep the pointer beside `cc::regions`.

### [medium] [CONFIRMED] `constant_eval_path` is a thread-local list of stack frames that no `longjmp` unwinds
`src/frontend/c/constant-eval.cpp:302` (pushed at 331, 592, 665, 1059; popped only on a normal return).  `report_fatal` (to a recovery point or `c->bail`) and `job_fail` jump over the pops: the bit-precise paths under `eval` call `report_fatal` (`bitint.cpp:532,619,647`), and any `VBUG` under `eval` does.  Afterwards the thread-local points into a dead frame, and the next evaluation on that thread walks `p->prev` through reused stack (`:325`, `:585`, `:659`, `:1052`) comparing `owner`/`sym`: a false "cycle" (a constant silently not folded) or a wild read — later in the same TU after a recovery, or in the next job of a batch.  Smallest fix: `constant_eval_path = nullptr` in `recovery_restore` and `translation_unit_init`; better, pass the path as an argument of the evaluator (the comment says emit workers evaluate concurrently, so it cannot be a context field).

### [medium] [CONFIRMED] Fixed process-wide tables with no eviction, no growth and a silent "cache off" when full
- `header_cache_key_table`, 65536 slots (`pp/header-cache-key.cpp:6-11`, `:117-167`).  A key is (file pointer, options signature, search directory, include depth `nfile`, spelled path, system flag), so one header yields a key per depth and per signature.  No load cap: as the table fills, every miss probes up to all 65536 slots (`k < 1u << BITS`), and a full table returns null — no recording, no serving — for the rest of the process.  Keys of files that were re-read (a new `lex::File`) are never removed.
- signature table, 65536 strings (`:24-58`): one per distinct option string and one per *prefix* of each distinct search path; when full `header_cache_signature_intern` returns `PP_HEADER_CACHE_NONE` and `pp_open` turns the header cache and the include-answer cache off for that TU (`translation-unit.cpp:196-199`) without a word.
- include answers, 131072 slots, stop inserting at 3/4 (`include.cpp:440-443`); `include_answer_count` is incremented on every refused insert too, so it only ever grows.
- macro canonical table: 64 probes, then "keep the per-TU one" (`macro.cpp:65`, `:131`), after which a main-file macro can no longer be equal by pointer between TUs and header-cache entries that read it stop matching.
- the header cache's entries: stored until `header_cache_memory_limit`, default 8 GB (`next-token.cpp:15-23`, `header-cache-publish.cpp:566-570`), then storing stops; nothing is evicted, so the first 8 GB of a long build are kept and the rest of it gets no cache.
n here is distinct (header × depth × option set) over a process's life: the kernel build fits by design (the comments say what kbuild does); a vbuild process over a large C++ tree or a build server is where the cliffs are.  Smallest fix: counters and one diagnostic line (`-fvir-stats`-style) when a table refuses, a load cap on the key table so misses stay O(1), and drop `nfile` from the key if entries do not depend on depth (not verified).

### [low] [CONFIRMED] Parser state is saved and restored by hand around builtin bodies, with fields left out
`src/frontend/c/builtin-body.cpp:187-232`: `body_parse` saves `tk[4]`, `ntk`, `prevloc`, `prevflags`, `lz_on`, `lz_hc`, `lzc`, `lze`, `lzz`, `rec`, `fn` and restores them one by one.  `prevkind` and `prevctr` (the other half of `prev8`, `ccint.h:144-151`) are not saved, so after a builtin with a C body the "previous token" is the body's last token for kind-based checks; `ndops`, `dead`, `unevaluated`, `in_loop`, `cnd` are trusted to balance.  An error inside the body does not restore anything (`c->rec = nullptr`, so `report_fatal` ends the TU; see the ARCHITECTURE finding for builder contexts).  Fix: save `prev8` whole; put the cursor fields in one struct so save/restore is an assignment.

### [low] [SUSPECTED] Per-thread buffers are kept for the process, and threads are not
Thread-locals holding mappings with no release at thread exit: the lexer's arena and scratch (`lex.cpp:1916`, `:1949-1950`), `output_spare` (`pp/text-output.cpp:15`), `recording_spare_tokens`/`_spellings`/`_buffers` (`pp/header-cache-record.cpp:287-289`: reservations of 384 MB, 256 MB and nine more arrays up to 512 MB of address space each, `header-cache-internal.h:305-331`), `record_scratch_thread` (`record-parse.cpp:14`), `cc::regions`.  The lexer arena is immortal by design (cached files live in it); the others are lost when a worker thread ends.  What settles it: whether batch and vbuild compile on a fixed pool (`port/task.cpp`) or on threads per pass as `job-regions.h:12` says.

### [low] [CONFIRMED] `translation_unit_run` does not check its `malloc`
`src/frontend/c/translation-unit.cpp:434`: `translation_unit_open` checks (`:414-417`), the main entry does not, and `translation_unit_init` memsets through the pointer.  Fix: the same two lines.

### [low] [CONFIRMED] The declaration cache's option key hashes struct padding
`src/driver/declaration-cache.cpp:557-565` hashes the bytes of `cc::Options` up to `outfd`; the struct has padding there (`bool fp_environment` between `int`s, `cc.h:662`; after `X86Features` groups).  The driver fills it with a designated initializer (`job.cpp:584`), which does not promise zeroed padding; two equal option sets can then get different trie roots (a silent cache miss, never a wrong hit).  Fix: `memset` before filling, or hash the fields.

## PERF

### [medium] [CONFIRMED] `__has_builtin` is a linear `strcmp` scan of the whole builtin table
`src/frontend/c/builtins-registry.cpp:1736-1751` (`builtin_is_known`, the hook `pp::builtin_known`, called from `pp/builtin.cpp:221,350` for `__has_builtin` and `__has_constexpr_builtin` after a failed binary search of clang's reference table): six `strcmp` against exception names, then `for (i = 0; builtin_table[i].name; i++) strcmp(...)`.  n is the table: hand rows + `target-builtins.inc` + every x86 instruction and the 1,978-line stencil list, several thousand entries; queries are per `__has_builtin` in headers (libc++'s `__config` and `<type_traits>`, the x86 intrinsic headers: hundreds per C++ TU, each of which misses or lands late in the scan).  The table already has a name directory for `builtin_lookup(id)`.  Fix: intern the name and use the directory (or `common::StringIndex`, as `ast-builder.cpp:887` does).

### [medium] [CONFIRMED] Location → line walks every line mark; guard and `#pragma once` checks walk every file
- `src/frontend/pp/source-map.cpp:52-55`: `location_line` scans `line_marks` backwards for the file's last mark at or before the offset.  n = line marks, up to 65536; a preprocessed input (`.i`, ccache/distcc style, reduced test cases) has one per include transition, thousands.  Every diagnostic, `__LINE__` and `-g` line lookup pays it.  Fix: marks are appended in location order per file — binary search, or a per-file first-mark index.
- `src/frontend/pp/include.cpp:579-594`: `include_guard_is_known` scans all file entries (and all contexts) for each guard-skipped include when `-E`, `-H` or `-Wunused-macros` is on.  n = entered files (thousands in C++), times skipped includes (tens of thousands): `-E` of a large C++ TU does 10^7-10^8 steps here.  Fix: a per-TU bit on the file (the `guard_open` fact is per `lex::File` per TU).
- `src/frontend/pp/header-cache-key.cpp:171-180`: `once_file_find` is linear over the TU's `#pragma once` files with two loads per element, called for every non-guard-skipped include (`include.cpp:818`) and per once-mark in header-cache validation and serving.  n = once files (MSVC STL, Skia, most modern C++: thousands).  Fix: a bit in a per-TU table indexed by a dense file number, with the dev/ino alias resolved once when the file is first seen.

### [low] [CONFIRMED] Signature interning is a linear scan under a global mutex, per search directory, per TU
`src/frontend/pp/header-cache-key.cpp:29-58`, called `ndirs + 2` times from `header_cache_signatures_get` (`:78-111`) in every `pp_open`, with a 128 KB `malloc`/`free` around it.  Each call walks all interned signatures (up to 65536) comparing lengths and `memcmp`ing equal-length ones, holding `signature_mutex`, so all compile threads serialize here; the prefix strings make the work quadratic in the number of `-I` directories.  n = ndirs (20-40 for the kernel, 100+ for V8/Skia) × distinct signatures in the process.  Fix: hash the string and keep a small open-addressed index; chain the prefix signatures (id of prefix i = intern(id of prefix i-1, dir i)) so no string grows.

### [low] [SUSPECTED] Left-leaning operator chains: quadratic checks while parsing, unbounded recursion after it
`src/frontend/c/expression-parse.cpp:780-847`: `binary_operators_parse` builds `a op b op c ...` in a loop, so the AST's depth is not bounded by the parser's stack guard (`:667`).  Per operator it evaluates the whole left operand again: `cc::eval(c, l, ...)` for `&&`/`||` (`:796`) and `expression_overflow_warn` → `cc::eval(c, sub0, ...)` for `+ - *` of signed type (`expression-warnings.cpp:487-491`), each of which descends the left spine before it can fail on a non-constant leaf: O(n²) in the chain length n.  And the post-parse walkers recurse over that depth without a guard: `uninitialized.cpp`, `reach.cpp`, `return-path.cpp`, `unused-value.cpp`, `conversion.cpp:224` (`expression_has_side_effects`), `lowering.cpp` contain no `stack_guard_low` (the evaluator does, `constant-eval.cpp:1013`).  Generated code with 10^5-term sums or `||` chains would show both.  What settles it: a 200,000-term `x+1+1+...` under the stress suite.  Fix: an "is constant / not constant" bit per node set when it is built, and the guard in the four walkers.

### [low] [CONFIRMED] A builtin with a C body is lexed and parsed again at every call
`src/frontend/c/builtin-body.cpp:132-176`, `187-232`: each use of a body builtin copies its text, runs the lexer on it, interns its identifiers and appends its tokens to the TU's lazy-token array (`lzt`, 16 bytes a token, kept to the end of the TU), then parses it.  n = calls of such builtins; `<immintrin.h>`-heavy code has thousands.  Fix: tokenize a body once per TU (or per process: the text is a literal) and replay the token range.

## MEMORY

### Record sizes (counted from the declarations)
| record | bytes | where | note |
|---|---|---|---|
| `lex::Token` | 16 | `lex.h:110` | off, len, id, kind, flags, 2 pad; one array per cached file, reserved at `size + 2` tokens then trimmed |
| `pp::Ptok` | 24 | `pp.h:44` | pointer, len, id, loc, kind, flags, ctr |
| `cc::LazyToken` | 16 | `ccint.h:33` | a third token form, for lazy bodies |
| `cc::Node` | 24 | `cc.h:491` | + 8 (`span`) + 4 (`paren`) per node in side tables = 36 |
| `cc::Ctype` | 32 | `cc.h:102` | + 32 in `ptrc` (8 slots of 4 bytes per type, indexed by qualified type) = 64 |
| `cc::Sym` | 104 | `cc.h:322` | 24 of them (`raw`, `definition`) are the builder's; `plb/ple/tdef/defloc/nref` are for diagnostics only |
| `cc::UnitSymbol` | ~80 | `cc.h:362` | second copy of each symbol for builder units |
| `cc::Field` | 56 | `cc.h:139` | 9 bytes of `debug_*` for C++ `-g` |
| `cc::Tag` | 88 | `cc.h:187` | 16 bytes of `debug_*` |
| `Attrs` | 208 | `ast.h:69` | per declaration with any attribute |
| `pp::Macro` | 56 | `pp-internal.h:168` | |
| `pp::FileEntry` | 64 | `pp-internal.h:229` | one per *entered* file and one per skipped include when dependencies are on |
| `pp::PpContext` | ~112 | `pp-internal.h:189` | ×32768 reserved |
| `cc::Context` | ~120 KB | `ccint.h:98` | malloc + memset per TU |
| `pp::Context` | ~300 KB | `pp-internal.h:399` | five 4096-entry caches and two 4096-pointer directories; zeroed per TU by the region release |

### [medium] [CONFIRMED] Reservations: 24 GB of address space per concurrent C TU, 16 GB shared, more per thread
`src/frontend/c/translation-unit.cpp:68-112` reserves 22 regions per job: 4 GB each for nodes, the heap and lazy tokens, 2 GB each for spans and lazy spellings, 1 GB each for types, symbols, lists, the integer pool, `ptrc`, parentheses, and eleven smaller ones — 24.4 GB.  The preprocessor adds 1 GB + 4 GB + 384 MB (2^24 scratch tokens) + 64 MB + contexts per job (`pp/translation-unit.cpp:180-214`), the recorder's per-thread arrays about 2 GB more, and the process the 16 GB shared region (`file.cpp:17`) and the directory cache.  All untouched pages cost nothing, and `reserve.h` exists so that `ulimit -v` counts only touched memory; but the stated goal is "reservations at most clang's", and 6 jobs × 30 GB + 16 GB is about 200 GB of mappings where clang reserves none.  It also fixes hard limits that fail as "translation unit too large" (`:42`) rather than growing.  Smallest step: size the per-job regions from the input (tokens of the main file and its cached headers are known before parsing) with the current sizes as caps; the 1 GB `ptrc` (a cache with eight 4-byte slots per type) can be a hash of the pointer types actually made.

### [medium] [CONFIRMED] The header cache's default budget is 8 GB with no eviction
`src/frontend/pp/next-token.cpp:15-23` (`VXX_HC_MAX_MB`, default `8 << 30`), enforced only as "stop storing" (`header-cache-publish.cpp:566-570`).  A compiler that may hold 8 GB of cached header expansions (plus skeletons, macros and answers outside the budget) is far above clang's footprint for the same build, and the budget is spent on whichever TUs came first.  Fix: a default tied to what the cache saved (it has statistics), and eviction or generation reset at the epoch the lexer should already be advancing.

### [low] [CONFIRMED] Fixed-capacity arrays written without a bound check
`p->files` is reserved for 2^20 entries (`pp/translation-unit.cpp:203-205`) and appended at `include.cpp:528`, `:536`, `:655` with no check; `dependency_add` appends one per *skipped* include when `-MD` is on (`:807`, `:826`), so the count is the number of `#include` directives executed, not of files.  Past 2^20 the write leaves the region.  (`line_marks` and the pragma tables do check: `directive.cpp:590`, `include.cpp:556`, `warning-state.cpp:24,84`.)  Fix: one `file_entry_new()` with the check and a fatal "too many files".

## BUGS

### [medium] [CONFIRMED in code, reach SUSPECTED] The 32-bit location space overflows silently
`src/frontend/pp/include.cpp:530`, `:548`, `:661` and `header-cache-serve.cpp:276` advance `next_location_base` (a `uint32_t`) by each entered file's size with no check anywhere (`rg next_location_base`: 13 uses, no comparison).  Every *entry* of a file takes its size again, so a TU that includes an unguarded 1 MB table 4,096 times, or a preprocessor-iteration library, wraps; `location_file_entry`'s binary search (`source-map.cpp:13-22`) then maps locations to the wrong file: wrong diagnostics, wrong `__FILE__`/`__LINE__` and debug lines, no error.  clang reports "source location space exhausted".  Fix: check in the one place that advances the base and make it a fatal error.

### [low] [CONFIRMED] Scratch copies are allocated before the "nothing to convert" returns
`src/frontend/lex/lex.cpp:2423-2425` vs `:2466-2467` (`file_digit_separators_join`) and `:2501` vs `:2521-2522` (`file_c89_convert`): a file-sized block of the immortal per-thread arena is taken, then the function returns the original file.  Under `-std=c89` this is every file with a `//` comment, per lookup (see the OWNERSHIP finding).  Fix: `region_trim(b, 0)` before returning `f`, or decide first.

### [low] [SUSPECTED] `include_answer_count` is charged for inserts that are refused
`src/frontend/pp/include.cpp:441-443`: `fetch_add` runs before the capacity test, so once the count passes 3/4 of the table every further miss still increments it; a 32-bit counter in a long-lived process eventually wraps and re-opens inserts into a table that is three quarters full of immortal entries.  Needs about 4 × 10^9 cache misses, so cosmetic today; fix with a load before the add.
