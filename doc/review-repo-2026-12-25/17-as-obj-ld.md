# as / obj / ld / platform / runtime — review notes

Reviewed by reading at 1a884b98a4.  Nothing was built or run.  Line numbers
are of the files in the worktree.

## Coverage
Module total: 60,635 lines (`wc -l` of every file in `src/as`, `src/obj`,
`src/ld`, `src/platform/*`, `src/arch/{a64,x64}/{as,obj,ld}`, `src/runtime`,
`src/include/{as,obj,ld,platform}`).

Read in full:
- `ld/ld-internal.h` (1198), `include/ld/ld.h` (85), `ld/region.cpp` (135),
  `thread-pool.cpp` (32), `link-entry.cpp` (44), `link-context.cpp` (47),
  `input-mapping.cpp` (101), `global-symbols.cpp` (107), `input-load.cpp`
  (180), `lazy-archive.cpp` (186), `object-validate.cpp` (302),
  `symbol-resolution.cpp` (243), `link-run.cpp` (537), `input-sections.cpp`
  (160), `string-merge.cpp` (200), `section-gc.cpp` (171),
  `output-file-write.cpp` (125), `macho-probe.cpp` (31), `vlink-main.cpp` (43)
- `platform/win/pe-linker-internal.h` (294), `pe-linker.cpp` (362)
- `as/as-internal.h` (585), `include/as/as.h` (68)

Read in large part (the named ranges):
- `ld/dso.cpp` 1-300 of 434; `ld/section-assignment.cpp` 1-120 of 333;
  `ld/section-placement.cpp` 52-112; `ld/diagnostics.cpp` 1-60;
  `ld/objcopy.cpp` (2349): outline, state, string table 250-290, both mains
- `include/obj/obj.h` 1-330 of 526; `obj/obj.cpp` 10-107 and outline;
  `platform/linux/elf.cpp` 129-240 and outline
- `platform/win/pe-input.cpp` 48-150, 435-582, 1124-1346 of 1346;
  `pe-layout.cpp` 10-156, 350-392; `pe-resolve.cpp` 15-62, 614-660;
  `pe-options.cpp` 15-40 and the growth sites; `pe-options-msvc.cpp` 116-151,
  240-252; every `pe_*_reset`
- `platform/darwin/macho-linker.cpp` (2303): 150-365, 525-636, 749-790,
  1015-1026, 1071-1352
- `as/as.cpp` 60-96, 459-560, 953-1040 and outline; `arch/x64/as/asm.cpp`
  1249-1470, 1622-1644; `arch/x64/as/sse.cpp` 17-110;
  `arch/a64/ld/thunk-creation.cpp` 20-175
- `runtime/runtime-internal.h` 1-60, `float-rounding.c` 1-40, `build.sh`

Outline only (function list, sizes): `platform/win/coff.cpp`,
`platform/darwin/macho.cpp`, `pe-export.cpp`, `pe-write.cpp`,
`arch/x64/as/{gpr,avx,sys}.cpp`, `arch/a64/as/enc.cpp`,
`ld/dynamic-executable.cpp`, `as/dwarf-line-table.cpp`, `as/macro.cpp`.

NOT read: `ld/relocatable-link.cpp` (but its end), `script-*.cpp`,
`expression-eval.cpp`, `eh-frame*.cpp`, `dynamic-sections.cpp`, `ifunc.cpp`,
`symbol-table-*.cpp`, `section-write.cpp`, `program-headers.cpp`,
`file-layout.cpp`, `undefined-report.cpp`, `option-parse.cpp`,
`compact-relocations.cpp`, `arch/a64/ld/relocation-{scan,apply}.cpp`,
`arch/x64/ld/relocation.cpp`, `arch/*/obj/fixup.cpp`,
`platform/win/unwind.cpp`, `platform/darwin/apple-dialect-translate.cpp`,
`as/{expression,data-directives,call-frame-information,coff-directives,
conditional,section,symbol,variable-items}.cpp`, `arch/a64/as/{parse.cpp,
sve.inc}`, `arch/x64/as/{x87,intel}.cpp`, all of `runtime/*.c` beyond the
two files above (in particular `runtime/linux/unwind.c`, 1331, and
`seh-handler.c`, 423), `doc/PLAN-win64.md` and `doc/PLAN-msvc.md` (only
grepped), `doc/STATUS.md` (the module's lines only).

## State of the module
Three linkers of three generations share an entry point and little else.
The ELF linker is the mature one: a per-link `ld::Context`, a lock-free
global table, parallel passes on `port::task`, every input offset validated
once in `object-validate.cpp`.  The PE linker is a single-threaded port of
lld's COFF model whose whole state is ~70 file-scope variables cleared by
five hand-written reset functions; the Mach-O linker has a context but
`malloc`s per record, reads files instead of mapping them, has fixed limits
(256 archive members) and quadratic archive resolution.  Each brought its own
arena, hash table, file-mapping list, option parser and byte-order helpers;
`common/` is used for archives (ELF, Mach-O, nm), string tables (ELF and COFF
writers, PE) and the task pool.  The assembler and the object model are one
design, shared by ELF, COFF and Mach-O writers; x86-64 has one encoder for
text and for the code generator, arm64 has two.  There is no archiver in the
tree any more.

## DUPLICATION

### [high] [CONFIRMED] Three linkers, three of everything that is format-independent
- arena: `ld/region.cpp:77` (8 MB mmap blocks, thread-local cursor),
  `platform/win/pe-linker.cpp:79-123` (`pe_alloc`, 1 MB malloc blocks),
  `platform/darwin/macho-linker.cpp:216` (`macho_alloc` = one `calloc` per
  record, freed field by field in `macho_context_destroy` :1071) — beside
  `common/region.h` and `port/job-regions.h`, which `as/` and `obj/` use;
- global symbol table: `ld/global-symbols.cpp:57` (lock-free open
  addressing), `pe-input.cpp:95-148` (chained, `pe_hash`),
  `macho-linker.cpp:317` (`common::StringIndex`, the only one on `common/`);
- input files: `ld/input-mapping.cpp:13` (`port::file_map_fd` +
  `file_map_record`), `pe-input.cpp:48` (`port::file_map_read` + its own
  `pe_mappings` list), `macho-linker.cpp:1117` (`read` into `calloc`'ed
  memory), `ld/objcopy.cpp:213`;
- diagnostics: `ld::Diagnostics` (ld.h:34) serves ELF, Mach-O, objcopy, nm;
  the PE linker has `pe_error`/`pe_warn` (pe-linker.cpp:158-186) with the
  limit of 20 and lld's "too many errors" text written again, unlocked;
- section GC: `ld/section-gc.cpp`, `pe-resolve.cpp:746` (`pe_mark_live`);
  Mach-O accepts `-dead_strip` and does nothing (macho-linker.cpp:1289);
- the dispatch's "options that take a value" list: `ld/macho-probe.cpp:14-16`,
  `pe-linker.cpp:342-346`, and each real parser (`ld/option-parse.cpp`,
  `pe-options.cpp:562`, `macho-linker.cpp:1264-1300`).  The lists already
  disagree (see BUGS, Mach-O dispatch).
Harm: every fix (the leak, the reset bug, OOM handling, validation) has to be
made three times, and was not.  Smallest step: move the PE linker onto
`ld::region_alloc`/`ld::file_map`/`ld::Diagnostics` and a `PeContext`
(mechanical: the state is already listed in one place per file); one
`first_input_format(argc, argv)` that uses the parsers' own option tables.

### [medium] [CONFIRMED] Two archive readers; the only archive writer is inside the PE linker
`common/archive-reader.cpp` is used by `ld/input-mapping.cpp:35`,
`macho-linker.cpp:1185` and `ld/objcopy.cpp:2006`.  The PE linker parses
`ar` headers, long names and both symbol tables itself
(`pe-input.cpp:1132-1309`, 180 lines) and detects archives itself
(`pe-resolve.cpp`).  An `ar` writer exists only as `pe_ar_header` /
`pe_implib_write` (`pe-export.cpp:339-376`), with a private byte buffer
(`pe_bytes_put`, :211) beside `common/buffer.h`.  Fix: `pe_archive_member`
on `common::ArchiveCursor`; the symbol-table decoding can stay.

### [medium] [CONFIRMED] objcopy carries its own tail-merging string table
`ld/objcopy.cpp:250-445` (`objcopy_string_table_*`, ~190 lines:
"StringTableBuilder (ELF, optimized)") beside `common/string-table.h`, which
`platform/linux/elf.cpp:111`, `platform/win/coff.cpp:418` and
`pe-write.cpp:69` use for the same job.  Fix: call
`common::string_table_layout`/`_fill`.

### [medium] [CONFIRMED] A hand-written open-addressing hash table per use
In `ld/` alone: `lazy-archive.cpp:18-60`, `symbol-resolution.cpp:38-106`
(COMDAT signatures), `dso.cpp:30-83`, `global-symbols.cpp:57-105`,
`section-placement.cpp:52-89` (name cache), `string-merge.cpp:97-163`,
the `-r` section map and the thunk redirect map (ld-internal.h:540-549),
`objcopy.cpp:266`; in PE `pe-input.cpp:95-148` and `:1311-1343`; each with
its own grow loop.  `common/string-index.h` (used by `macho-linker.cpp:351`
and `ctx->dyn.xstr_index`) covers the name-keyed ones.  Harm: ~400 lines, and
three of them `calloc` without a check.  Fix: the four name -> id tables
(lazy, COMDAT, DSO, PE globals) on `common::StringIndex`.

### [medium] [CONFIRMED] Byte loads/stores and align-up written per file
`common/bytes.h` has the loads, stores, `valign_up` and `valign_skew`.
Private copies: `platform/linux/elf.cpp:122,372-380` (`al`, `p16/p32/p64`),
`platform/darwin/macho.cpp:395,564,811-815`, `obj/objimpl.h:56` (`put`),
`macho-linker.cpp:243-276`, `pe-linker.cpp:220` and
`include/platform/win/coff-format.h:174-200` (`pe_rd*/pe_wr*`),
`ld/ld-internal.h:1072-1098` (`u32_load`, `u64_store`, `value_align_up`,
`value_align_skew`), `arch/a64/obj/fixup.cpp:33`.  LEB128:
`as/as-internal.h:481-500` and `platform/win/coff.cpp:635` beside
`common/leb128.h`.

### [medium] [CONFIRMED] The ADRP immediate patch is written eight times
`(imm & 3) << 29 | ((imm >> 2) & 0x7ffff) << 5` at
`arch/a64/ld/relocation-apply.cpp:212,229,264,272,311,323`,
`arch/a64/ld/dynamic.cpp:100`, `platform/darwin/macho-linker.cpp:736`
(`macho_page21_store`, with `macho_lo12_store` and `macho_load_store_scale`
:719-748 repeating the ELF linker's LO12 scaling) and
`arch/a64/obj/fixup.cpp:99`.  `include/arch/a64/a64.h:356` already has
`a64_adrp()`.  Fix: `a64_adrp_patch(loc, pages)` and `a64_lo12_patch` in
`a64.h`.

### [medium] [SUSPECTED] arm64 has two encoders, x86-64 one
x86-64: the code generator turns records into the assembler's operands and
calls its encoder (`arch/x64/codegen/obj.cpp:1-2`).  arm64:
`arch/a64/codegen/obj.cpp` (1105 lines, `a64_encode_record` :134) builds the
words itself and `arch/a64/as/enc.cpp` (5412) builds them from mnemonics;
they share only the field builders of `include/arch/a64/a64.h:207-358`.
Confirmed duplicate inside that: the logical-immediate rule, `a64_logimm`
(`arch/a64/as/enc.cpp:154`) and `a64_logical_immediate_is_encodable`
(`arch/a64/codegen/logical-immediate.cpp:13`).  What would settle the rest:
a per-opcode comparison of `a64_encode_record` with `enc.cpp`'s kinds.

### [low] [CONFIRMED] `runtime/` soft float against `include/common/softfloat.h`: justified
The runtime is freestanding C for the target and may not use the operations
it implements (`runtime-internal.h:27-39`); `softfloat.h` is host C++.  One
rounding routine and one layout module serve every format.  No finding; an
md5 lives privately in `as/dwarf-line-table.cpp:730` (the only user).

## ARCHITECTURE

| file | lines | largest function (lines) |
|---|---|---|
| `arch/a64/as/enc.cpp` | 5412 | `k_lsui` region ~780, `a64_asm` 342 |
| `arch/x64/as/avx.cpp` | 3795 | `x64_i_avx` :18, ~1490; then an 1800-line table |
| `ld/objcopy.cpp` | 2349 | `objcopy_run` :797, ~755 |
| `platform/darwin/macho-linker.cpp` | 2303 | `macho_link` :1251, ~1050; `macho_relocations_process` :749, ~265 |
| `arch/x64/as/asm.cpp` | 1644 | `x64_emit` :715, ~320; `x64_as_instruction_assemble` :1249, ~190 |
| `ld/dynamic-executable.cpp` | 1550 | `dyn_write` 298, `dyn_after_scan` 250 |
| `as/as.cpp` | 1448 | `directive_dispatch` :459, ~495 |
| `as/dwarf-line-table.cpp` | 1367 | `dwarf_line_program_finish` 286 |
| `platform/win/pe-input.cpp` | 1346 | `pe_obj_parse` :663, ~330 |
| `platform/win/pe-options.cpp` | 979 | `pe_options_parse` :562, 417 |
| `ld/link-run.cpp` | 537 | `link_run` :28, 507 (the whole file) |

### [high] [CONFIRMED] The PE linker is one link's worth of globals
About 70 mutable file-scope variables: `pe-linker.cpp:61-83` (`cfg`, the
object/import/global arrays, hash, arena), `pe-options.cpp:24-34`,
`pe-input.cpp:19-22`, `pe-resolve.cpp:30-41`, `pe-layout.cpp:15-35`,
`pe-write.cpp:19-32`.  Reset by `pe_state_reset` (pe-linker.cpp:256) and
`pe_input_reset`, `pe_resolve_reset`, `pe_layout_reset`, `pe_write_reset`.
Checked each variable against the resets: cleared, except
`pe_machine_name` (KNOWN, in the report), `pe_msvc`/`pe_msvc_lib_env*`
(cleared at the start of the next parse, pe-options.cpp:564-566, the array
itself leaked, see OWNERSHIP) and `pe_err_stream`/`pe_prog`/`pe_dirfd` (set
per link).  Harm: PE links cannot run concurrently (one lock,
pe-linker.cpp:319), every new variable needs a line in a reset function, and
one was already forgotten.  Fix: a `PeContext` struct holding them, zeroed
by allocation.

### [medium] [CONFIRMED] Three places call `exit(1)` on out of memory inside a library
`pe-linker.cpp:85-89` (`pe_oom`, 9 callers), `macho-linker.cpp:227,238,1023`.
The linkers run inside vbuild and vtest (`bin/vbuild/link.cpp:315`,
`bin/vtest/snapshot.cpp:160`): the process ends without the message going to
the link's `err`.  The ELF linker uses `common::out_of_memory()`.  House rule:
one failure path.

### [medium] [CONFIRMED] AGENTS.md describes tools and directories that are gone
`src/utils/` (fixdep, `ar.cpp`, `shell.cpp`) and `src/server/` do not exist;
no `var`/archiver is in the tree (`rg` finds no `ar_main`), yet
`src/CMakeLists.txt:70` documents `VCCRT_AR` as "default vcc's own var" and
`runtime/build.sh:39` falls back to `ar` from PATH.  `vnm`/`vobjcopy` are
`ld/objcopy.cpp`, not `ld/` "and `vobjcopy`/`vnm`" as separate parts.
`include/ld/ld.h:2-9` still says "for the arm64 kernel build (step 2.8)",
"written with a single write" (it is a mapped temporary file,
`output-file-write.cpp:17`) and omits that PE links take a lock too.
`runtime/README.md` and `doc/STATUS.md:46` say the runtime is MinGW's
`libvccrt.a` only; `cmake/runtime.cmake:7-19` also builds `libvcc` for Linux
(with `runtime/linux/unwind.c`, 1331 lines) and macOS from it.
`ld/ld-internal.h:1-16` names files `.c`.

### [medium] [CONFIRMED] objcopy and nm keep their run in globals; the lock is in the caller
`ld/objcopy.cpp:58` (`objcopy_diagnostics`) and `objcopy_options`
(memset at :1562) are file-scope; `nm_main` (:2100) shares the diagnostics.
The mutex that makes this safe is in `bin/vtest/snapshot.cpp:149`
("objcopy and nm keep their state in globals: one at a time").  A second
in-process caller (vbuild) would have to know.  Fix: take the lock in
`objcopy_main`/`nm_main`, or pass a context as `ld_main` does.

### [low] [CONFIRMED] A pending input is three things in one struct
`ld/input-load.cpp:37-41,58-63`: a `PendingMember` with `path == NULL` is a
marker whose `file_bytes` pointer carries an integer (a DSO index or a
candidate count) and whose `size` is `SIZE_MAX` or another count, decoded at
:77-87.  Fix: a `kind` field.

### [low] [CONFIRMED] The arm64 thunk pass runs for x86-64 links
`ld/link-run.cpp:380` calls `a64_ld_thunks_create` whatever the machine;
`arch/a64/ld/thunk-creation.cpp` has no x86 test (see PERF).

### [low] [CONFIRMED] A module header included by relative path from another module
`arch/x64/codegen/obj.cpp:7` includes `"../as/operand.h"`; headers another
module includes belong in `src/include/` (AGENTS.md, Layout).

### [low] [CONFIRMED] The object model is `ElfObj`/`elf_*` for all three formats
`include/obj/obj.h`: `ElfObj::format` selects COFF, the Mach-O writer reads
the same model, `ElfSym` carries COFF-only fields (:155-161).  Naming
only; a rename is a mechanical refactor.

## OWNERSHIP

### [medium] [CONFIRMED] A failed ELF link leaks the global symbol tables; every link leaks three arrays per object
`ld/link-run.cpp:90` (`global_table_init`, `input-load.cpp:139`) maps four
arrays with `region_large_alloc`, a plain `port::memory_map`
(`region.cpp:67`) that is not in the block list `regions_free` walks.
`global_table_free` runs only at the successful end (link-run.cpp:529) and at
the end of `-r` (`relocatable-link.cpp:551`).  Every `return 1` between them
(link-run.cpp:95-129, undefined symbols at :186, :347, :374, :404, :508)
leaves them mapped: 168 bytes x capacity, capacity >= 4096 and 2-4 x the
number of global references.  Also link-run.cpp:193-202: `local_needs_got`,
`local_needs_tlsgd` and `local_ifunc` are `calloc`'ed per object (unchecked)
and never freed, on success too; `ctx->dyn.xstr_index` is freed only on the
success path (:530).  Harm: vtest and vbuild link in-process, thousands of
times; each failed link keeps its tables.  Fix: the three arrays from
`region_alloc` (already zeroed); `region_large_alloc` records its mapping
with `file_map_record` so that `regions_free` unmaps what is left.

### [medium] [CONFIRMED] KNOWN-in-report: `pe_machine_name` survives the link that set it
`platform/win/pe-options.cpp:34` (one line; already reported).

### [low] [CONFIRMED] `pe_msvc_lib_env` is dropped, not freed
`pe-options.cpp:565` sets the `realloc`'ed list (`pe-options-msvc.cpp:116`)
to null at the start of each parse and no reset frees it: one small block
per MSVC-style link.  `pe_search_dirs` is grown by two schemes on one array:
`PE_PUSH_STR` (pe-options.cpp:478, capacity := count on every push) and
`pe_msvc_push` (count + 1 `realloc`); it works because neither trusts
`pe_search_dir_capacity`, which is then a dead variable.

### [low] [CONFIRMED] Process-wide Mach-O SDK cache is filled from the first link's environment
`macho-linker.cpp:349-361`: `macho_libsystem_text`, `macho_export_index`,
`macho_sdk_version` are read once under a lock (:534) from `$SDKROOT`
(:342) and never again; a later link with another SDK gets the first one's
exports.  Never freed (intended).

### [low] [CONFIRMED] Per-thread scratch kept for the life of the pool
`ld/symbol-table-locals.cpp:41-42`: a `thread_local` `malloc`'ed array sized
by the largest object's local count, never freed; `malloc` unchecked (:57).
`arch/x64/as/asm.cpp:1325`: `static thread_local char rb[4096]`.

### [low] [CONFIRMED] `ld::thread_count` is a process global set by each link
`ld/thread-pool.cpp:9`, written at `link-run.cpp:30` and by `--threads`.
Safe only because ELF links hold `link_lock`; `ld-internal.h:11-16` says so.

Checked and fine: `ld/thread-pool.cpp` is a 32-line wrapper over
`port::task_parallel_for` (no second pool); the region cursor's generation
counter (`region.cpp:82-87`) keeps a pool thread from using a freed block;
mapped inputs of a finished ELF link are unmapped through `file_maps`
(`region.cpp:121`); `output_image_discard` removes the temporary file on the
one error path after it exists (link-run.cpp:506-509).

## PERF

### [high] [CONFIRMED] The PE linker and the Mach-O linker are entirely single-threaded
No `parallel_for`/`port::task` use in `platform/win/pe-*.cpp` or
`platform/darwin/macho-linker.cpp` (`rg`), against the project goal
(parallel, separate I/O and CPU threads) and against the ELF linker, whose
parse, resolve, scan, merge and write passes are parallel.  n = objects and
relocations; a Windows V8 or Skia link reads, resolves and relocates
thousands of objects on one core.  The file-scope state (ARCHITECTURE) is
what blocks it.

### [medium] [CONFIRMED] Lazy archives: every member is fully validated, sequentially, and copied
`ld/lazy-archive.cpp:64-107` (`lazy_object_globals`) runs
`object_is_valid` on every member of every non-whole archive on the main
thread; that function walks every relocation of the object
(`object-validate.cpp:187-200`).  The members that are extracted are then
validated again in parallel (`object_parse`, :265).  And :73-77: a member not
8-aligned in the archive — every member of a regular archive sits at 4 mod 8
or 0 mod 8 after its 60-byte header — is `memcpy`'ed whole into the arena
before its symbol table is looked at, extracted or not.  n = bytes and
relocations of all archive members (libc.a: 1,700 members; a static
libv8_base.a: GBs).  The archive's own symbol index is not used.  Fix: the
lazy pass needs only the header, section headers and `.symtab` checks (split
`object_is_valid`), read with unaligned loads; or take names from the
archive symbol table as the PE linker does (`pe-input.cpp:1184`).

### [medium] [CONFIRMED] Mach-O archive resolution is a triple loop with `strcmp`
`macho-linker.cpp:1147-1173` (`macho_member_needed`): for each external
definition of a member, every symbol of every loaded object is compared by
`strcmp`; called for every untaken member on every round of the fixed point
(:1205-1219).  Cost ~ members x member symbols x all loaded symbols x rounds.
The context already has a name index (`macho_global_find_or_add`, :317) that
this pass does not use.  Today's inputs are small test programs with
`libvcc.a`; any real program makes it the whole link time.

### [medium] [SUSPECTED] PE partial sections: sorted insert with `memmove`, linear finds
`pe-layout.cpp:94-115` (`pe_partial_get`): binary search, then a `memmove`
of the tail per new (name, characteristics) pair: O(P^2) pointer moves;
`pe_partial_find` :117, `pe_output_get` :136, `pe_output_find` :148 are
linear with `strcmp`; :371-385 restarts the scan of all partials after each
`.idata` move.  P is small unless names keep their `$` suffix
(`pe_strip_suffix`, :175, decides); settle by counting P on a C++ MinGW
link.  COMDAT lookup being quadratic is KNOWN (R24-46).

### [medium] [CONFIRMED] x86-64 links walk every code relocation twice for arm64 thunks
`ld/link-run.cpp:378-389` runs `a64_ld_thunks_create` for every machine;
pass 0 calls `a64_ld_thunk_calls_collect`
(`arch/a64/ld/thunk-creation.cpp:20-88`), two sequential loops over all
relocations of executable sections looking for `R_AARCH64_CALL26/JUMP26`.
On x86-64 none match.  n = relocations in `.text` (tens of millions for V8),
single-threaded.  Fix: `if (!ctx->inputs.x86)` around the loop.  In the same
function (:163-175, arm64) each out-of-range call scans all thunks made so
far linearly: quadratic in thunks for images past 128 MB of text.

### [medium] [SUSPECTED] Section-to-script matching is one thread and one glob walk per distinct name
`ld/section-assignment.cpp:78-93` loops over all input sections on the main
thread; `section-placement.cpp:52-89` caches by name, and a miss matches the
name against every pattern of every output section in script order.  With
`-ffunction-sections` every `.text.<mangled>` is a distinct name, so the
cache never hits: sections x patterns glob matches (millions x ~100).
`section-gc.cpp:64` makes the same call per section.  Settle with
`VLD_TIME=1` on a `-ffunction-sections` link ("assign sections").

### [low] [CONFIRMED] x86 mnemonic lookup is a chain of fifteen family functions
`arch/x64/as/asm.cpp:1439-1463`: `x64_family_assemble` calls each family in
turn until one knows the mnemonic; each family runs `strcmp` over its own
local tables (`sse.cpp:25-72` is one of several in `x64_i_sse`).  A mnemonic
of a late family costs hundreds of `strcmp`s per instruction.  n =
instructions of assembler text (kernel `.S`, `-S` round trips, the ymm/zmm
records that `arch/x64/codegen/obj.cpp:15-19` sends "through the assembler's
text").  Fix: one generated mnemonic -> (family, row) table.  The directive
dispatch (`as/as.cpp:486`) switches on the first letter and is fine.

### [low] [CONFIRMED] `region_unmap` scans the list of all mapped files
`ld/region.cpp:53-60`: linear in files mapped, under the lock, once per
object unmapped at the end of a link: O(files^2); 10^4 objects = 10^8
compares.

### [low] [CONFIRMED] PE undefined-symbol report is (all symbols) x (undefined)
`pe-resolve.cpp:625-655`; error path only.

KNOWN: R24-46 (ELF writer group headers, `platform/linux/elf.cpp:160`, and PE
COMDAT lookup are quadratic); R24-62 (a script whose addresses never settle
hangs; an archive not named `.a` is loaded whole, `input-load.cpp:25`).

## MEMORY

Record sizes (fields counted, 64-bit):

| record | bytes | where | per |
|---|---|---|---|
| `ld::GlobalSymbol` | ~144 (+24 in three parallel slot arrays) | ld-internal.h:266 | table slot, capacity 2-4 x global references |
| `ld::InputSection` | ~112 | :170 | section header of every object, kept or not |
| `ld::Object` | ~176 | :101 | object |
| `ld::MergeInput` pieces | 12 | :207 | string or constant |
| `ld::PeChunk` | ~184 | pe-linker-internal.h:61 | input section; 9 fields used by synthetic chunks only |
| `ld::PeSymbol` | ~96 + a copy of the name | :113, pe-input.cpp:137 | global and every static symbol |
| `obj::ElfSym` / `ElfFix` / `ElfFrag` | 72 / 48 / 72 | obj.h | symbol / fixup / fragment |

### [medium] [CONFIRMED] The global table is sized by references, four arrays wide
`ld/input-load.cpp:139-161`: capacity = next power of two above
2 x (sum over objects of global symbol entries) + 4096; four `mmap`s of that
capacity: names 8, words 8, `names[]` 8, `GlobalSymbol` 144.  The sum counts
each name once per object that mentions it, so for 2,200 objects x 5,000
globals capacity is 32 M slots: 5.4 GB reserved for perhaps 1 M distinct
names.  Only touched pages are resident, but the reservation is far above
lld's.  Fix: size the dense arrays (`names`, `globals`) by a distinct-name
estimate and grow, or reserve and commit lazily with a smaller slot table.

### [medium] [CONFIRMED] Per-thread reservations of the assembler and object model: about 11 GB
`obj/obj.cpp:12-18,34-58`: arena 4 GB, fixups 1 GB, symbols 256 MB twice,
sections 64 MB, 8 M fragments x 72 bytes = 604 MB.  `as/as.cpp:1093-1103`:
expansion text 4 GB, definitions 1 GB, statement 16 MB.  Address space only
(mapped where touched), but per thread and above clang's; the stated rule is
"reservations at most clang's".

### [low] [CONFIRMED] `PeChunk` is one struct for 20 kinds
`pe-linker-internal.h:61-97`: `sym`, `target`, `target2`, `target3`,
`value`, `str`, `bytes`, `aux`, `aux_count` (68 bytes) serve synthetic
chunks only, on every input section.  `std::variant` or a side record.

### [low] [CONFIRMED] Merged sections are limited to 4 GB without a check
`ld/string-merge.cpp:141` and `ld-internal.h:211-213`: piece offsets are
`uint32_t`, `size` is 64-bit and is cast; a merged `.debug_str` past 4 GB
wraps silently.  An error where `size` passes `UINT32_MAX` is enough.

## BUGS

### [medium] [CONFIRMED] Mach-O dispatch misses links whose command line has `-platform_version` (or `-e`, `-l x`) before the first object
`ld/macho-probe.cpp:13-18` skips one value after `-o`, `-T`, `-arch`, `-L`,
`-syslibroot` only.  `macho_link` itself accepts `-platform_version` with
three values (`macho-linker.cpp:1293`).  With `-platform_version macos 14.0
14.0 x.o` the probe takes `macos` for the first input, cannot open it and
returns false; the link goes to the ELF linker, which reports "not an ELF64
little-endian file".  clang's ld64 command line puts `-platform_version`
before the objects.  Also: only thin `MH_MAGIC_64` is recognised (:24), so a
link whose first input is an archive is not Mach-O either; `pe_link_wanted`
has the same gap although its comment says "(or an archive of them)"
(`pe-linker.cpp:327,354`).  Fix: probe the first argument that names an
existing file, or share the parser's option table.

### [medium] [CONFIRMED] A wide-character merge section without a final terminator is read past its end
`ld/string-merge.cpp:33-41` (the counting loop) stops at `q + es <= n`, but
the second loop :55-63 searches for the zero element with `for (;;)` and no
bound.  A `SHF_MERGE|SHF_STRINGS` section with `sh_entsize` 2 or 4 whose
last element is not zero (size a multiple of `entsize`, so
`input-sections.cpp:81` accepts it) reads beyond the section and the
mapping.  The `es == 1` path checks (:26-30).  Fix: report "string is not
null terminated" when the counting loop leaves without a zero element.

### [medium] [CONFIRMED] Mach-O: archive members past 256 are dropped without a message
`macho-linker.cpp:1193-1195`: `count == MachoArchiveMembersMax` -> `continue`.
Symbols those members define become "undefined" errors or, with
`--vroom-stubs`, something worse.  `ctx->archive_bytes` holds 8 archives
(:1184); a ninth is loaded but never freed.  Fix: an error, or grow.

### [low] [CONFIRMED] Mach-O load commands are read before their size is checked
`macho-linker.cpp:568-600`: `cmd`/`sz` are loaded at `lc` before `lc + 8` is
known to be inside the load commands (a too-large `ncmds`), and
`LC_SEGMENT_64` reads `lc + 64`, `LC_SYMTAB` `lc + 8..24`, after only
`sz >= 8`.  A truncated object is read up to 60 bytes past its end (heap, or
the next archive member).  `o->symbols` (:597) is used at whatever alignment
`symoff` has.

### [low] [CONFIRMED] Unbounded recursion on prefix words in the assembler
`as/as.cpp:974-984`: each `{vex}`/`{evex}` recurses into
`statement_assemble`; `arch/x64/as/asm.cpp:1306,1321`: each `lock`, `rep`,
`data16`, segment prefix recurses into `x64_as_instruction_assemble` (frame
with `mn[32]` and four operands).  A statement may be 16 MB
(`as/as.cpp:1103`), so `rep rep rep ...` overflows the stack; in-process,
that is the whole build.  Fix: a loop, or a count of at most 4 prefixes.

### [low] [SUSPECTED] x86 register aliases: a statement longer than 4 KB is cut silently
`arch/x64/as/asm.cpp:1325-1367`: once any `name = %reg` alias exists, each
statement's operands are copied through `rb[4096]`; the copy loop stops at
`sizeof rb - 16` and, if an alias was substituted, the statement is replaced
by the truncated copy.  Settle with a long `.byte`-free instruction line
(e.g. a macro-expanded operand list) after an alias definition.

### [low] [CONFIRMED] Unchecked `calloc`/`malloc` in the ELF linker
`ld/lazy-archive.cpp:32`, `symbol-resolution.cpp:69`, `section-gc.cpp:17-19`,
`link-run.cpp:193-202`, `symbol-table-locals.cpp:57`: a null result is
dereferenced.  All have `ld::region_alloc` (which fails through
`common::out_of_memory`) as the drop-in.

KNOWN (TODO.md): R24-44 (vlink x86-64: discarded COMDAT reference becomes 0,
unchecked overflows, GOTPCRELX, merge sections with relocations); R24-46
(65,280 sections in the ELF writer, 32,767 in the PE linker); R24-47
(Mach-O writer: weak branch patched, absolute symbols dropped); R24-62
(linker script hang; archive not named `.a`); R24-30 (`link-mingw.cpp`
`-Wl,` overflow, in the driver).
