# Review of the repository as it is, 2026-12-25

A review of the whole tree by reading, at `origin/main` = `1a884b98a4`
(merge of #1619, 2026-12-25 02:07).  Not a review of history: a sibling
review reads the commits of 2026-12-24 one by one, and this one did not read
its output.  Nothing was built or run.

**How it was done.**  Twelve read-only reviewers, one per module, each wrote
notes as it went; the high-severity findings were then checked against the
code by the author of this report.  It was done in two passes.  In the
first, seven reviewers finished and five were stopped from the user's side
after a few minutes.  The user then asked for those five again: the Rust
front end, the C front end with the preprocessor and lexer, the driver and
tools, the assembler/linkers/object writers, and `common/` + `port/` with
the cross-module view.  All five finished.  Their findings are in the
"Second pass" block at the end of each stream, numbered on from the first
pass; where they settle or correct a first-pass item, that item says so.
See "Per module" at the end for what was read in full, sampled, or not
read: no module was read completely.

**Conventions.**  Paths are relative to `src/` unless they start with
`doc/` or name a top-level file.  Each finding has a severity (high, medium,
low) and CONFIRMED (the code and its callers were read) or SUSPECTED (with
what would settle it).  KNOWN marks what `TODO.md` (its "Review of
2026-12-24", items R24-n), `doc/STATUS.md` or a plan already records; those
are one line.  Sizes of records are counted from the declarations, not
measured, unless a `static_assert` is named.  Complexity claims say what n
is; none was measured.

Earlier reviews are not repeated.  `AGENTS.md` names
`doc/REVIEW-cxx-codegen.md`, `doc/REVIEW-vir-lowering.md` and `doc/quality/`;
none of them is in the tree any more (TODO.md says their open items became
R24-63 to R24-91).

## Summary

The tree is in the middle of three migrations at once, and most of what is
wrong follows from that rather than from carelessness in the small.  The
new C++ analysis (sema2, 178k lines) is clean on the house rules where the
old one was not: no thread-locals, no globals, no `?:`, no allocating
containers, typed handles throughout, no project-specific switches.  The
same holds for VIR's format (a 16-byte instruction, a small block record).
What is weak is one level up:

- **Two complete C++ front ends are both production**, chosen per file by
  the command line, and they share almost nothing behind the parser.
  About 205k lines die with the old one, but not by deleting a directory:
  the parser, the preprocessor's feature answers and the dumps depend on it.
- **State is passed sideways.**  sema2's `Context` (55 arrays, 76 state
  fields, 17 friends), `Substitution` (20 public mode flags),
  `InitializationRules` (six public flags), `Lowering` (75 state members)
  are steered by fields that callers set and restore by hand, and success
  is inferred from diagnostic counts in about 45 places, which
  `doc/STYLE-sema.md` forbids.
- **Lookups by linear scan** over lists that grow with the translation unit
  sit on paths that run per instantiation, per call argument, or per
  closure.  Each is cheap to fix; together they are the likely reason sema2
  is not yet faster than what it replaces (KNOWN as a number, not as these
  causes).
- **Work is done and thrown away**: a conversion is resolved to rank a
  candidate and again to apply it; virtual table layouts are rebuilt on
  each question; the VIR pipeline reruns 43 of its 105 rows to clean up
  after other rows and copies the whole function after each that changed.
- **Memory is reserved at format limits and never given back**: over
  200 GiB of address space per compiling thread in VIR alone, about 72 GiB
  more for object output, and what a thread once touched stays resident.
- **`AGENTS.md` describes a tree that no longer exists** (`src/server/`,
  `src/utils/`, `frontend/cplusplus/lower/`, the pre-IR, the `bench/*.py`
  harnesses, the review documents) and does not mention sema2, the Rust
  front end, `vbuild`'s in-process role or `vtest`.

**Fixed since**: O1 for `vbuild` (the epoch advances before each prefix
group), O18, B6, B7, B8, the wide strings and Mach-O archive members of B10;
B9 was fixed before this review landed.  B1 and B2 are in #1636.  Of item 10
the cleanup list (O2, O4, O19 to O21) is open.

### The ten things to fix first

1. **arm64: early returns and sibling calls do not restore q8-q15** (B1).
   A miscompile by reading; smallest fix is two lines.
2. **arm64 lowering `longjmp`s through a dead frame** when it refuses a
   function with exceptions (B2).  One `setjmp` in `virbuild_function_try`.
3. **`-g` (and `-std=`, the target, a prefix) selects which front end
   compiles a file** (A1).  Debug and release objects of one source can
   disagree on symbols and on `__has_builtin`.  Decide the order in which
   the six open "Switching" rows close, `-g` first.
4. **The include/token/directory caches are never revalidated** in a
   long-lived process: the epoch they compare against is never advanced
   (O1).  Either advance it per build step or delete the epoch and stat.
5. **sema2: hidden declarations are found by walking the scope's whole
   hidden list**, which also holds every specialization (P1).  Quadratic
   class instantiation in `std`.  Chain per name.
6. **sema2: one conversion, resolved twice** (D2, P2): rank, discard,
   apply.  Keep the ranking's result in the `ConversionSequence`.
7. **sema2 lowering: per-question rebuilds** (P3-P6): closure numbering
   (quadratic per name), vtable/VTT layouts, linkage, ABI classification.
   One per-class and one per-declaration side table removes all four.
8. **VIR: reservations per thread** (M1).  Register the arrays in one list
   and drop pages above a keep size after a large function.
9. **VIR: the pass table's rerun rows** (A4).  Replace "previous changed"
   flags by dirty facts per row before adding more passes; this also
   bounds the cost of whole-function canon (KNOWN).
10. **A job that fails leaves state behind** (O2, O4, O18-O21): there is
    no cleanup list behind the one failure path.  A failure on a helper
    thread of `task_parallel_for` exits the whole process, and on the
    caller's thread it leaves the loop record linked on a dead stack; the
    driver leaks region sets and an output descriptor; sema2 leaks its
    model; the ELF linker its symbol tables; the PE linker keeps `-m`.
    One `job_at_exit(fn, arg)` list in `common/fail.h`, run after the
    jump, replaces three private mechanisms.

The second pass adds four of the same weight:

11. **Every translation unit adds immortal memory to the 16 GB shared
    preprocessor region** (M12), an estimated 100 to 200 KB each; when it
    is full every later job in the process fails.  Intern the predefine
    text by content.
12. **About 60 private hash tables, 75 hash functions and 95 hand-written
    growth loops** outside `common/` (D17).  One integer-keyed map and set
    in `include/common/` covers about 40 of the 60 tables; the typed
    containers already exist, in the C++ front end's include directory.
13. **The tree holds what the house rules forbid** (A21): about 2,700
    lines of known-failure lists, skip tables and baselines, read by
    `vtest`; and two ways for a run to pass on failure (B11, B12).
14. **Three linkers share an entry point and little else** (D18, A22):
    the PE linker keeps one link in about 70 file-scope variables and
    calls `exit` on out of memory, inside processes that link in-process.

Then, as housekeeping with a large effect on every later review: rewrite
`AGENTS.md`'s Layout section from the tree (A2).

---

## 1. DUPLICATION

### High

**D1. The back half of the C++ front end exists twice.**  CONFIRMED at file
level; the migration itself is KNOWN (`doc/PLAN-sema2-migration.md`,
"Switching").
`driver/job.cpp:146-160` picks one analysis per unit.  Behind the old one:
`frontend/cplusplus/emit/` (9.5k), `vir-build/` (18.4k), `abi/` (10.5k).
Behind sema2: `sema2/lower/` (29k) and sema2's layout files.  Written in
both: Itanium mangling (`abi/itanium/mangling/`, 7.8k, against
`sema2/lower/mangling*.cpp`, 4.6k), vtable layout (`emit/vtable-layout.cpp`
519 against `sema2/lower/vtable-layout.cpp` 546), vtables, typeinfo,
linkage, visibility, static storage and init order, builtins, the claims
writer.  Shared: only `include/frontend/itanium/` (the letter tables and
writer), `operators.inc` and `codegen/gen.h`.  No include or call crosses
between `sema/` and `sema2/` in either direction.
Harm: every rule fixed after the fork must be found in the other; the plan
itself names PRs 1587 and 1594 as not carried over.
New here: the 18 "front-end-neutral" rule headers in
`include/frontend/cplusplus/` (`vtable-layout.h`, `typeinfo-plan.h`,
`call-rules.h`, `symbol-linkage.h`, ...) are included only from `emit/` and
`vir-build/`, take `SemanticAnalysis`/`EntityIndex`, and so die with sema1
instead of being the shared layer they were cut out to be.
Fix: none smaller than finishing the switch; see A1 for the order.

**D2. sema2: a user-defined or braced-list conversion is resolved to rank a
candidate, discarded, and resolved again to apply it.**  CONFIRMED.
`frontend/cplusplus/sema2/rules/initialization/initialization.cpp:1757-1759`
(`convert_argument` ignores `ConversionSequence::by`) reaches
`initialization/constructor-call.cpp:911-946` (`user_converted`), which runs
`UserConversionRules::to_class` from scratch;
`rules/overload/list-conversion-sequence.cpp:104-141` (`list_object`) ranks
by running `list_initialize` under a `Diagnostics::Trap` and returns only
the function.  Breaks invariant 2 of `doc/PLAN-sema2.md` ("each conversion
classified once and its result kept"); ranking and application read
different flags (`constructor-call.cpp:920` mutates one by hand), so they
can disagree.  Fix: `convert_argument` applies `sequence.by` +
`sequence.second` for the user-defined form; the list trial's `Expression`
is kept in the sequence when the trap did not spring.

**D3. sema2 lowering re-implements C-level semantics the C walker has.**
CONFIRMED.  `sema2/lower/`: `wide.cpp` (680), `wide-builtins.cpp` (653),
`extended-floating.cpp` (695), `half-values.cpp`, `complex.cpp` (535),
`atomic-operations.cpp` (716), `atomic-values.cpp`, `vectors.cpp` (1726),
`x86-builtins.cpp` (876), `inline-assembly.cpp` (758),
`bit-field-units.cpp`, `bit-cast.cpp`: about 7.6k lines for `__int128`,
x87/binary128, `_Float16`, `_Complex`, `_Atomic`, GNU vectors, x86
builtins, asm and bit-field units, all of which `codegen/walk/` and
`codegen/vir/lower-*.cpp` also have.  `vir-build/` (sema1) is a third
copy that dies; this one stays.  KNOWN in direction (TODO R24-60: C through
a shared VIR library); the size and the file list are new.  Fix: the
shared library takes these first, since two live users exist today.

**D4. arm64 and x86-64 lowerings repeat the function-level steps.**
CONFIRMED.  `arch/a64/vir/function.cpp` against `arch/x64/vir/function.cpp`,
fourteen steps, the same in both (arm64 lines, then x86-64 lines): the
block before the save point (62-64; 17-22), copies of returns (146-160;
165-180), `order_adjust`, identical (220-225; 157-162), address-taken
labels (161-181; 914-920), the returns-twice scan (375-382; 542-546), the
32-bit result (396-398 and again 524-526; 874-877), whether tail calls are
allowed (399-405 and again 527-533; 879-881), allocation failure (428-433;
695-700), the allocation check (437-441; 701-706), the driver record
(505-520; 884-895), `vir_try` and `VSETJMP` (564-574; 734-741), `setjmp`
forcing callee-saved registers (587-591; 900-901), spill slots (607-611;
838-842), a label per block (628-634; 843-845).  About 250 lines twice.
Also twice, and already drifted: switch planning
(`arch/a64/vir/switch.cpp:19-121`, `arch/x64/vir/switch.cpp:49-119`; arm64
honours `cleanups_disabled` for tables, x86-64 does not) and the
allocator's edit and edge-move case analysis
(`arch/a64/vir/moves.cpp:197-341`, `arch/x64/vir/moves.cpp:921-1024`),
which is where parallel-move bugs live and where each target has its own
refusals.  Fix: a "prepare" step in `codegen/vir/lowering-driver.cpp` that
does the scans, the allocation, its failure report, the `setjmp` (B2) and
the labels, with the target giving frame layout and five move callbacks.

### Medium

**D5. VIR: nine readers of an integer constant, and they disagree on
i32.**  CONFIRMED.  `vir/alias.cpp:31` (shared: `b | c << 32`, no sign
extension); private ones that sign-extend at `vir/pass/if-conversion.cpp:49`,
`unroll.cpp:410`, `condition-merge.cpp:74`, `vectorize.cpp:300`; others at
`aggregate-copy.cpp:109`, `pointer-inductions.cpp:50`, `loop-rounds.h:20`,
and the simplifier's.  See B4 for the effect.  Fix: one
`vir::constant_signed(f, v)` in `vir.h` that reads the type.

**D6. VIR: a loop is found by at least eight private routines**, and its
counter analysis lives in three structs.  CONFIRMED.  `vir/loops.cpp`,
`vir/pass/natural-loop.h:13`, `unroll.cpp:58`, `unroll-branches.cpp:66,164`,
`delete-loops.cpp:41`, `pointer-inductions.cpp:37`, `loop-rounds.h:77`,
`simplify.cpp:47`, `block-order.cpp:75`, the vectorizer's.  Fix: passes
take `loops_build`'s result; one `CountedLoop` record.

**D7. VIR: copying blocks through a value map, five times.**  CONFIRMED.
`vir/pass/unroll.cpp:897`, `unroll-branches.cpp:435`, `loop-rounds.h:298`,
`vectorize.cpp:1627`, `vir/inline.cpp:282` (the only one that handles
switch, asm, landing pad and vector-constant lists; the others refuse or
use fixed buffers).  Fix: `Editor::copy_mapped`.

**D8. sema2: three sequences written two to seven times that have already
drifted.**  CONFIRMED.
(a) The instantiation life cycle (Defining, then Defined / Diagnosed /
Unsupported): `sema2/rules/template/instantiation.cpp:105`, `:616`, `:663`,
`:1337`, `:1422`, `:1746`, `:2436`; the class copy leaves `NotBegun` on one
failure path so the failing match repeats on every later `complete()`
(`:1716`).
(b) "What completes a class": `rules/class/class-specifier.cpp:673-724`
against `instantiation.cpp:2369-2387`; different steps and a swapped order,
intent not recoverable from the code.
(c) A member function's substituted declaration:
`instantiation.cpp:2748`, `:2916`, `:1829`; the member-template copy lacks
`not_declared_twice`, the friend copy lacks `returnable`.
Fix: a guard object for (a); the shared steps into
`ClassCompletion::complete` for (b); one `substituted_signature` for (c).

**D9. sema2: reference binding has a third decider.**  CONFIRMED.  The
first two (`rules/overload/implicit-conversion-sequence.cpp:262-351`,
`rules/initialization/initialization.cpp:1529-1645`) are KNOWN
(`doc/PLAN-sema2.md`, "One authority per semantic question").  Not in the
plan: `rules/expression/pointer-casts.cpp:345-503` (`reference_cast`),
which also runs the whole binding twice (`:486-489`).  Likewise
`copy_initialize` (`initialization.cpp:637-761`) re-derives which standard
conversion applies beside `ConversionSequenceRules::standard`.

**D10. C++ front end: the old lexer and a second identifier table
survive the move to the C preprocessor.**  CONFIRMED; goes beyond TODO
R24-40.  The phase 1-3 lexer (about 1.5k lines in
`frontend/cplusplus/lexer/`) has one caller chain left, re-lexing `#pragma`
text (`pragmas/pragma-directive.cpp:571-587`).
`include/frontend/cplusplus/identifier-table.h` numbers identifiers the
preprocessor already interned; `TokenStream::c_spellings` is a second copy
of every token's spelling.  Dead with it: `SourceFiles::open`,
`SourceFile::open/map`, the line-marker code, every non-`c_preprocessor`
branch, `MacroDefinition`, `DynamicMacro`, `DirectiveKind`, `StatMemo`;
`find_directive` and `string_literal_of` are declared and defined nowhere.
Fix: pragma text tokenized by the C lexer; delete the rest.

**D11a. Back ends: two record structs of the same 16 bytes, and arm64's
frame code four times.**  CONFIRMED.  `codegen/rec/record.h` (`Record`)
and `arch/a64/codegen/instruction.h:157-170` (`A64Record`) have the same
fields; because there are two, the shared record passes take a stride,
field offsets and `void *` (`codegen/codegen-internal.h:1183-1216`,
`arch/x64/codegen/lower.cpp:376-397`).  arm64's prologue and epilogue are
written as object items (`arch/a64/codegen/func.cpp:92-149`), as text
(`:753-830`, `:888-934`) and once more as records (`:449-488`); the fourth
copy is the one that is wrong (B1).  KNOWN in part (TODO R24-90).

**D11. Three builtin tables.**  CONFIRMED.
`frontend/cplusplus/vir-build/function-internal.h:1354-1410` holds about
250 libm names as string arrays in an inline function of a header, searched
linearly; `frontend/c/libbuiltins.inc` is the C front end's table of the
same fact; sema2 has its own.  The first dies with sema1.

### Low

- **D12.** sema2: five hand-written open-addressing tables with the same
  probe, load test and grow loop (`sema2/storage/type-interner.h:40`,
  `storage/name-index.h:22`, `model/index-map.h:20`, `model/index-set.h:18`,
  `storage/specialization-keys.cpp:66`).  Two can be `IndexMap` instances.
  (The cross-module count is in D17.)
- **D13.** VIR: four analyses of "which bits are known"
  (`vir/known-bits.cpp`, `vir/facts.cpp:90` and `:136`,
  `arch/x64/vir/folds.cpp` near 850); the x86-64 lowering asks the two
  depth-bounded tree walks while the lattice answers for every value in one
  sweep (see P11).
- **D14.** VIR: `predecessor`, `block_of`, `block_dominates`,
  `location_of` written per pass (five, three, four and two copies; list
  in the reviewer's notes); the escaping-slots array reserved five times.
- **D15.** sema2 rules: three tables of the assignment operators, two cv
  subset predicates with opposite argument order, the "function or
  pattern function" idiom 48 times, the ordinal suffix four times
  (`rules/overload/overload-resolution.cpp:286`, `initialization.cpp:1065`,
  `statement/musttail.cpp:81`, `declaration/function-definition.cpp:449`).
- **D16.** `frontend/cplusplus/driver/compile.cpp` holds three copies of
  the unit set-up and two pipelines in one function (`:601-657` sema2,
  `:658-710` sema1).

### Second pass

**D17. About 60 private open-addressing hash tables in 49 files; `common/`
has no integer-keyed map.**  high, CONFIRMED (the reviewer's count by grep
and reading the hits; the author did not recount).  `common/string-index.h`
(string to index) has four user files.  Private tables: sema1 7 files,
sema2 6, `ld/` 9, `vir/` 5, the preprocessor 5, the C front end about 9
tables in 4 files, `codegen/` 3, and more.  With them go about 75
hand-written hash functions (the same mixing constants and FNV, `* 31`,
`* 33`, `* 131`: preprocessor 12, sema1 12, VIR 12, ...), about 95 raw
`realloc` growth sites outside `common/` and vtest (codegen 30 in 13
files, arm64 17 in one file, C 13, VIR 11, `ld/` 7, Mach-O 7) and five
private growth macros beside `vector.h`.  They differ in load factor and
growth, and some do not check `realloc`'s result
(`frontend/c/replay.cpp:47-65`, `ld/eh-frame.cpp:75`,
`platform/darwin/macho-linker.cpp:659,670`, `ld/objcopy.cpp:1555,1976`).
The one missing facility that removes most: sema2's `IndexMap` and
`IndexSet` (`frontend/cplusplus/sema2/model/index-map.h:20`,
`index-set.h:18`) moved to `include/common/`, which covers about 40 of
the 60.  See A23 for why they are not there.

**D18. Three linkers, three of everything that is format-independent.**
high, CONFIRMED.  The ELF linker (`ld/`), the Mach-O linker
(`platform/darwin/macho-linker.cpp`) and the PE linker
(`platform/win/pe-*.cpp`) each have their own arena (`ld/region.cpp:77`;
`platform/win/pe-linker.cpp:79-123`), symbol hash table, input mapping
list, diagnostics and option parsing.  The PE linker also parses archives
itself (`platform/win/pe-input.cpp:1132-1309`) beside
`common/archive-reader.cpp`, which the other two use, and holds the only
archive writer in the tree.  Fix, smallest first: the PE linker on
`common/archive-reader` and on `ld/`'s region and diagnostics.

Medium, CONFIRMED unless marked:
- **D19.** Command-line knowledge is written in at least nine places: the
  table (`driver/cmdline.cpp:888-1475`, about 300 rows),
  `driver/link-request.cpp:13-151` (two lists of options that take a
  value, 118 names), `driver/pch.cpp:164-196`, `driver/target-x64.cpp:
  22-159` (which overwrites table rows), the two link drivers, and four
  scanners in vbuild.  Two bugs come from the hand-kept lists (B8, B9).
  The Linux link line is built twice (`driver/link-linux.cpp:113-497`,
  `bin/vbuild/link.cpp:157-336`) and vbuild has its own response-file
  reader beside `common/response-files.cpp`.
- **D20.** Five byte or text buffer types and seven bump allocators
  across the tree; `port::file_write_all` (`include/port/file.h:163`) has
  no caller while six private write-all loops exist with three different
  behaviours (`driver/output.cpp:39`, `include/common/buffer.h:125`,
  `ld/output-file-write.cpp:104`, ...); LEB128, byte loads and stores,
  align-up and hex digits are written again beside `leb128.h`, `bytes.h`
  and `format.h` (`as/as-internal.h:485,493`, `platform/win/coff.cpp:635`,
  `platform/linux/elf.cpp:122,263,372-380`).
- **D21.** Linkers: `ld/objcopy.cpp:250-445` carries its own tail-merging
  string table beside `common/string-table.h`; the ADRP immediate patch is
  written eight times (`arch/a64/ld/relocation-apply.cpp:212,229,264,272,
  311,323` and two more); arm64 has two encoders (the assembler's and
  `arch/a64/codegen/obj.cpp`) where x86-64 has one (SUSPECTED extent).
- **D22.** C front end: `Sym` (104 bytes) and `UnitSymbol` (about 80) are
  the same record twice, and a C++ unit pays for both
  (`include/frontend/c/cc.h:322,362`, copied field by field in
  `frontend/c/ast-builder.cpp:40-72`); the four-step file conversion chain
  is written in `frontend/pp/include.cpp:109-123` and
  `frontend/pp/translation-unit.cpp:141-152`.
- **D23.** vtest: three case models bridged into each other (`Collected`,
  `CheckCases`, `Collector`); the in-process program runner written twice
  (`bin/vtest/vtest.cpp:715-782`, `bin/vtest/macho-run.cpp:60-108`);
  every test registered twice (`src/tests.cmake`, 109 entries;
  `src/ci-tests.cmake`, 123).
- **D24.** Rust: 128-bit arithmetic on two words written again
  (`frontend/rust/lower-wide.cpp:38-200`) beside sema2's and the walker's
  (D3; SUSPECTED identical, bodies not compared); the "which variant, load
  tag, per-variant fields" walk four times (`lower-calls.cpp:509-712`).
  What it shares is right: `FunctionBuilder`, `PassingRules`, the C AST
  builder, `common::integer_operate`.

---

## 2. ARCHITECTURE

### High

**A1. Which front end compiles a file depends on `-g`, `-std=`, the target
and `-fcxx-prefix=`.**  CONFIRMED (`driver/job.cpp:146-160`).  sema2 runs
only for C++20 and later, on Linux, without debug information, without a
prefix and without `-fcxx-dump=`.  Everything else is the old analysis:
older editions, every debug build, `vbuild`'s prefixes, Windows and Darwin.
The switch criteria are KNOWN (`doc/PLAN-sema2-migration.md`, "Switching").
Not recorded: the consequence for mixed links.  A debug and a release
object of the same source come from different manglers (the plan's own
"wrong symbols" lists differ per analysis: TODO R24-110, R24-126) and
different `__has_builtin` answers
(`frontend/cplusplus/sema/ext/clang/feature-checks.cpp:226` keys the
not-had list on `b.sema2`), so headers can preprocess differently with and
without `-g`.  A file can compile in one mode and be refused in the other.
Fix: close the `-g` row first, since it is the only criterion a user
flips inside one build tree; until then, say so in `doc/STATUS.md`.

**A2. `AGENTS.md` describes a tree that is gone.**  CONFIRMED.  It is the
file every session is told to obey.  Absent from the tree: `src/server/`
(vccd), `src/utils/` (fixdep, ar, shell), `frontend/cplusplus/lower/`,
`codegen/vir/preir.h` and the `lower-*.cpp`/`to-vir.cpp` pre-IR cut,
`doc/REVIEW-*.md`, `doc/quality/`, most `doc/RESEARCH-*.md`, and the
top-level `bench/` and `ci/` directories entirely: every command in its
"Build and test" section names a harness that is gone, replaced by
`vtest`.  Not mentioned at all: `frontend/cplusplus/sema2/`, `emit/`,
`vir-build/`, `frontend/rust/`, `bin/vbuild` compiling in-process,
`bin/vtest`, `bin/virprove`.  It still says "Windows x64 is paused" against
the user's later decision, and documents a kernel build through vccd.
Harm: reviewers and agents judge layering against rules for directories
that do not exist; several findings in this report had first to establish
what the layout is.  Fix: regenerate the Layout and Build-and-test
sections from the tree; one page.

**A3. sema2's god objects.**  CONFIRMED.  One of the four is KNOWN.
- `class Context`, `sema2/context/context.h:150-2001`: 1,851 lines, 55
  `OwnedArray` members, about 76 scalar state fields, 17 friends; rules
  assign its fields directly 71 times.  `doc/PLAN-sema2.md` says its parts
  "stay one class until a rule needs them apart"; that point has passed.
- `class Lowering`, `sema2/lower/lowering.h:100-1601`: one class across 25
  files, about 75 state members, per-unit and per-function state mixed
  (see O5).
- `ExpressionRules` (`rules/expression/expressions.h`, about 330 methods,
  13 friends) and `InitializationRules` (about 110 methods, also owning
  the constant-expression helpers and the warning walker).
- `TemplateRules` + `Substitution` (`rules/template/templates.h:194-1426`)
  have the shape the plan criticises in `DeclarationRules` and no plan
  names them.  `DeclarationRules` itself is KNOWN
  (`doc/PLAN-sema2-declarations.md`, D2-D7 not started); its header has
  grown from the 1,436 lines the plan records to 1,791.
Fix, smallest first: a `FunctionState` struct inside `Lowering`; the
warning walker and constant helpers out of `InitializationRules`;
`Instantiator` (owning `needed_at` and the life-cycle guard of D8) out of
`TemplateRules`.

**A4. The VIR pipeline is 105 rows for 62 passes; 43 rows are reruns.**
CONFIRMED (`codegen/vir/pass-table.cpp:136-753`, flags resolved in
`codegen/vir/pipeline.cpp:150-185`).  `simplify` is 11 rows, `slot-copies`
and `dead-stores` four each, twelve passes twice.  Each rerun exists
because a later pass re-creates what an earlier one cleans, and each was
added for one program's pattern (the comments name them).  Order is
carried by five interacting row flags ("if previous changed", "with
previous", ...), and at least one comment already disagrees with its flags
(`pass-table.cpp:319-324`).  Every changing row ends in a whole-function
canon and a dominator rebuild (that cost is KNOWN:
`doc/PLAN-vir-incremental-canon.md`, `doc/PLAN-vir-passes.md` P10); CFG is
rebuilt by about 40 rows because canon keeps dominators but not the CFG.
Not recorded: the row structure as the cause of growth.  Fix: each row
declares the facts it needs dirty (slots, loads, branches, loops) and the
facts it dirties; the driver skips a row whose inputs are clean.  This
replaces the five flags and makes a rerun row an ordinary second listing.

### Medium

**A5. sema1 cannot be removed by deleting its directory.**  CONFIRMED.
- The parser builds a different tree per analysis: 14 tests of
  `behavior.sema2` in ten files (`frontend/cplusplus/parser/declaration/
  attribute-specifier.cpp:64,78,92`, `simple-declaration.cpp:216,431`,
  `decl-specifier.cpp:908`, `statement/statement.cpp:197,263`, ...).
- `sema/ext/clang/feature-checks.cpp` (the preprocessor's `__has_*`
  answers, for sema2 too) and `sema/ext/gnu/builtin-registry.cpp` (used by
  the parser) live in sema1's directory and include `sema.h`.
- `dump/dump.h:19` pulls `sema.h` into the token and syntax dumps.
- `-fcxx-prefix=` (what `vbuild` uses) exists only on sema1.
`doc/STATUS.md` lists `abi/` as "in use" without saying it goes (sema2 has
its own mangler).  Fix: move the three files out now; they are small.

**A6. Facts decided by the analysis are recomputed or guessed
downstream.**  CONFIRMED.
- sema2: linkage is decided in the lowering, by a recursive walk with a
  heap array on every question, from 17 call sites
  (`sema2/lower/linkage.cpp:20-195`).  [basic.link] is an analysis fact.
- sema2: every function symbol reaches the code generator as the
  fabricated C type `void f()`, retyped to `int f()` when it returns a
  32-bit integer, because that is the one thing the CPUs' lowerings read
  from the type (`sema2/lower/back-end.cpp:127-143`).  KNOWN in direction.
- sema2: unit-local symbol numbers (`$_N`) are assigned in the order the
  lowering happens to ask, in a `const` function through `mutable` arrays
  on the analysis context (`sema2/context/context.cpp:1903-1911`;
  `lower/lowering.cpp:473` calls it only for the side effect).  Any change
  of lowering order renames symbols.
- sema1: `emit/definitions.cpp:1747-1783` rebuilds odr-use by two passes
  over every semantic node; the mangler does a name lookup of its own by
  scanning the whole entity table for a namespace of that spelling and
  takes it if exactly one exists
  (`abi/itanium/mangling/expressions-written.cpp:1414-1432`).
Fix for the sema2 three: record linkage and the `$_N` at declaration, and
pass the one bit the lowerings need as a bit.

**A7. sema2: results and parameters travel through `Context` fields, and
success is inferred from diagnostic counts.**  CONFIRMED.
`context.explicitly_instantiated_at` is set at
`rules/template/template-declaration.cpp:971` and consumed by whichever
`instantiate_class` runs first (`instantiation.cpp:2309-2311`), which can
be a different class instantiated in between.  `pack_named`
(`rules/basic/name-lookup.cpp:101-104`), `alias_named`
(`rules/template/template-arguments.cpp:1181`), `head_access`, and the
counters `operators_chosen`, `binary_count`, `aligned_names`,
`jumps_reported` (`context/context.h:183,189,430-436,1435`) work the same
way.  `context.errors()` is compared before and after in about 45 places
(`instantiation.cpp:280,358,1750,2466`, eight in `constraints.cpp`, seven
in `argument-deduction.cpp`, `constructor-call.cpp:246,516`, ...) although
`doc/STYLE-sema.md` says "Never infer success by comparing diagnostic
counts".  Each works only while nothing between write and read performs
the same operation, and lookups, template-ids and instantiations nest.
Fix: return them.  `LookupResult` can say it named a pack;
`template_id_type` can return the alias with the type.

**A8. Shared VIR passes know the target.**  CONFIRMED; against
`doc/PLAN-vir-passes.md` ("Target opcodes") and `AGENTS.md`.
`vir/pass/simplify/lanes.cpp:206-212` reads an `Op::X86` code as
pand/por/pxor; `simplify/rules.cpp:1763` dispatches on `Op::X86`;
`vir/pass/vectorize.cpp:1922-1933, 2001-2017, 2119-2121` builds x86
instructions by mnemonic; `f->target == Target::X8664linux` decides
behaviour in `aggregate-copy.cpp:886` and others;
`hoist-loop-values.cpp:218-224` hard-codes register counts.  Fix: a target
facts record on the function (register counts, which lane operations
exist), and the x86 forms made by the `x86-operators` row.

**A9. sema2 storage: the typed boundary stops at two records.**
CONFIRMED.  `VariableRecord` serves five declaration kinds with fields
reused under other meanings: for a `static_assert`, `type` is the
condition's type and `value` a syntax node number; for a base using,
`value` is three flag bits (`sema2/storage/storage.h:111-122`,
`context/context.cpp:2057,2075,2126`).  `CompoundTypeRecord::bound` is one
`uint32_t` that is an array bound or one of four index types depending on
`kind`, checked by no one (`storage/type-interner.h:70-110`).  Fix: a
small table for aliases, asserts and usings (which also saves about 100
bytes each, M4); accessors that check `kind`.

**A10. `sema2/syntax/syntax.h` is 3,717 lines of hand-written tree
readers in a header**, about 200 inline functions that find a production's
parts by walking children by kind and order, included by 19 files.  The
grammar is then known in two places (the generator and these readers).
CONFIRMED.  Fix: teach the view generator the alternatives these readers
tell apart; move the rest to a `.cpp`.

**A11. `VCC_NOOPT` and other environment variables change generated
code**, in about 20 places in the back ends, although `AGENTS.md` says "No
environment variable selects an optimization".  KNOWN in part (TODO
R24-65).  `VCC_FREEZE_TEST` and `-fno-cxx-prefix-lazy` are dead switches
in sema1; a test aid is read from the environment on the driver path of
the C++ front end (`frontend/cplusplus/driver/compile.cpp`).

**A12. sema2: speculation is "run it under a Trap, then run it again"**,
and selection has side effects.  CONFIRMED.
`OverloadResolution::best_operator`
(`rules/overload/overload-resolution.cpp:741-829`) defines defaulted
members, instantiates, checks destructor access and marks functions used
while choosing, so trials under a trap instantiate and mark used.  Fix: a
free `function_chosen(context, at, f)` called by the call builders.

**A12a. `CodegenContext` is still arm64's emitter state, and x86-64 pays
for it.**  CONFIRMED.  `codegen/codegen-internal.h:119,1939` includes
arm64's instruction headers for every user; the context holds
`A64Record *records` (`:616`) and arm64's frame, jump-table and tail-site
fields among about 150.  x86-64 keeps its own in `X64LoweringContext`
(`arch/x64/codegen/x64-internal.h:226-290`), yet `codegen_context_init`
(`codegen/unit-emit.cpp:120-185`) still reserves the arm64 buffers for an
x86-64 unit.  Types named for arm64 serve both
(`A64AsmOperandX87 /* VIR, x86-64 */`, `codegen-internal.h:1644-1663`).
Fix: split it as x86-64 already did; reserve only the target's buffers.

**A13. `vbuild` is written against the allocating C++ library, by an
explicit exemption, and now hosts the compiler.**  CONFIRMED (second
pass).  `bin/vtest/check-std-headers.cpp:26-30` exempts `src/bin/vbuild/`
and `src/bin/virprove/` ("the host-only tools that link clang or Alive2,
and vbuild"; no reason is given for vbuild).  About 500 uses of
`std::vector`, `std::string`, `std::map`, `std::thread`.  It runs
`driver::job_run` on worker threads in its own process
(`bin/vbuild/prefix.cpp:546,621,634`; `doc/PLAN-build.md:25` says fork)
and `ld::ld_main` (`bin/vbuild/link.cpp:315`), on `std::thread` and
`port::thread_start`, outside the task pool's CPU budget.  No CI job or
test builds it (`cmake/vbuild-vccrt.cmake:4` is `EXCLUDE_FROM_ALL`).  No
banned header is included outside the exempt directories.

### Low

- **A14.** `codegen/vir/pass-table.cpp:147` and 90 more rows find their
  pass by a hand-counted name length (`pass_find("slot-forwarding", 15)`);
  a wrong count yields a null function pointer that is called when the row
  first runs.  Fix: `std::string_view` and a start-up check.
- **A15.** VIR dead fields: `Block::depth` (never written or read),
  `VirBlockFlagLoop` (parser and printer only), `PassInfo::needs` and
  `flags` (63 rows fill them, nothing reads them; `keeps` is 0 on all but
  four rows, so the analyses check checks almost nothing).
- **A16.** sema2: a hard limit of 64 function templates of one name called
  with explicit arguments
  (`rules/expression/expressions.h:941`, refused at
  `function-call.cpp:1341`); clang has none.
- **A17.** sema2: 77 `OwnedArray` uses in the expression rules and more in
  the template rules against `doc/STYLE-sema.md` ("never an
  `OwnedArray`"); two of the comments justifying them cite a scratch
  behaviour that `include/frontend/cplusplus/owned.h:634` no longer has.
  61 helper lambdas in `sema2/lower` and `context` against the house rule.
- **A18.** sema2 includes the C front end's headers in three places
  (`rules/expression/builtin-call.cpp:22-23`, `vector-builtins.cpp:15`,
  `lower/back-end.h:19` into every lowering file), one of them an `.inc`
  at one remove.
- **A19.** sema1's parser lookup has a depth bound of 16
  (`frontend/cplusplus/parser/declared-names.cpp:123`).
- **A20.** The walker is a template over its target with exactly one
  instantiation, and compiles C only (a C++ function that reaches it is an
  error); stale comments about a fallback and a direct emitter remain in
  `codegen/`.  Little is actually dead there: arm64 `opt.cpp`, `rec/`,
  `flow/` all have callers.  Dead by caller check:
  `a64_record_condition_set_last` (`arch/a64/codegen/a64-internal.h:148`);
  `em_mulconst` has only a test as caller (KNOWN, TODO R24-15); more is
  KNOWN (TODO R24-55; `doc/PLAN-x86-vir.md` XV6, 4,588 generated stencil
  lines).  Both lowering tables cite "unresolved differences (Q-VIRB-02)",
  which no document defines.
- **A20a.** x86-64 allocates registers twice for some functions; the
  arm64 lowering refuses valid C (`switch_lowering`, `large_frame_scratch`)
  depending on which register the allocator chose, so a small source
  change can make a refusal appear.  SUSPECTED for the second (see the
  back-ends notes, "Refusals").
- **No project hard-coding was found** in sema1, sema2, the parser, emit,
  abi or VIR: project names appear in comments only; what is recognised by
  spelling is clang's own special-casing of library names, each marked.

### Second pass

**A21. Known-failure lists, skip tables and baselines are in the tree**,
against the house rule (none).  high, CONFIRMED by listing.  Lines, file,
reader:

| Lines | File | What |
|---:|---|---|
| 1,459 | `scripts/cxx-lint-baseline.json` | clang-tidy counts per check and file (pre-commit) |
| 615 | `test/gcc-dg/skip.tsv` | 578 `drop`, 36 `xfail` |
| 170 | `test/cxx/sema/clang-failures.txt` | known failures |
| 111 | `test/cxx/sema/known-differences.txt` | exception rows |
| 87 | `test/gcc-torture/skip.tsv` | 86 `drop` |
| 57 | `test/cxx/parse/known-differences.txt` | exception rows, read by a script only |
| 39 | `test/tcc-tests2/skip.tsv` | 38 `drop` |
| 38 | `test/cxx/lex/known-differences.txt` | exception rows, read by a script only |
| 27 | `test/inline/skip.tsv` | 25 `drop`, 1 `xfail` |
| 25 | `test/builtins/consistency-failures.txt` | known failures |
| 19 | `scripts/cxx-mangle.passing` | no reader: dead |
| 18 + 13 | `test/gcc-dg/skip-aarch64.tsv`, `xfail-aarch64.tsv` | per-target rows |

plus `xfail` markers in about 74 test sources and three empty baselines
that can be deleted today.  Related: the "no `?:`" lint covers only
`frontend/cplusplus/` (`bin/vtest/check-conditional-operator.cpp:18-19`)
though the rule is tree-wide; `vlink-msvc-cmdline` still runs `clang` and
`llvm-ar` from the CI list (`ci-tests.cmake:61`,
`bin/vtest/suite-vlink-msvc-cmdline.cpp:548,609`), outside
`doc/PLAN-no-clang-in-tests.md`'s table.

**A22. The PE linker is one link's worth of globals.**  high, CONFIRMED.
About 70 mutable file-scope variables (`platform/win/pe-linker.cpp:61-83`,
`pe-options.cpp:24-34`, and the other `pe-*.cpp`), cleared by five
hand-written reset functions (`pe-linker.cpp:256`).  The reviewer checked
every variable against the resets: `pe_machine_name` is missed (O4) and
`pe_msvc_lib_env` is dropped without being freed.  It calls `exit(1)` on
out of memory (`pe-linker.cpp:85-89`, nine callers), as does the Mach-O
linker (`platform/darwin/macho-linker.cpp:227,238,1023`), inside vbuild
and vtest, which link in-process.  `ld/objcopy.cpp:58` and `nm` keep their
run in globals too, and the lock that makes that safe is in a caller
(`bin/vtest/snapshot.cpp:149`).  Fix: a `PeLink` struct as `ld/` has
`struct ld_context`; `exit` replaced by the job's failure path.

**A23. Two container libraries, and the shared one is the older, untyped
one.**  high, CONFIRMED.  `include/common/` holds the C-style macros and
structs (`VVECTOR`, `Buffer`, `StringIndex`); the typed, bounds-checked
containers (`OwnedArray`, `StableArray`, the enum array, typed indices)
live in `include/frontend/cplusplus/`, and the Rust front end already
includes them from there (`frontend/rust/syntax.h:18,28`), which also
counts its allocations in the C++ front end's statistics.  This is why
D17's copies exist: modules outside the C++ front end have no typed
container to reach for.  Fix: move `owned.h`, `stable-array.h` and
sema2's `IndexMap`/`IndexSet` to `include/common/`.

Medium, CONFIRMED unless marked:
- **A24. vccd is gone and nothing replaced it.**  `git log -- src/server`
  and `-- src/utils` end at "Remove vccd"; there is no top-level `ci/` or
  `bench/` (16 of 20 sampled harnesses that `AGENTS.md` lists do not
  exist), and no archiver in the tree (`var`, `ar.cpp`).  Remnants:
  `Environment::cxx_boundary` and `cxx_probe` have no writer;
  `common/fail.cpp:33` writes every fatal error twice ("the server's log
  too"); `lex::File::fixdep` (`include/frontend/lex/lex.h:128`) has no
  reader or writer; `bin/vbuild/server.cpp` is a 33-line one-job entry,
  not a server.  The long-lived multi-unit processes today are
  `v++ --batch`, `vtest` and `vbuild --shared-prefix`.
- **A25. The kernel is hard-coded into the driver.**
  `driver/cmdline.cpp:406-411`: the spelling `-D__KERNEL__` sets
  `vcc_kernel`, which changes code generation
  (`codegen/walk/expression.cpp:3677`: a call to an `error()`-attributed
  function left after folding is dropped).  The one project-specific
  behaviour switch found in the whole review.
- **A26.** The declaration cache is the C front end's but lives in the
  driver: `driver/declaration-cache.cpp` names 21 arrays and about 45
  fields of `cc::Context`, and `frontend/c` calls back through
  `include/driver/declaration-cache.h`: a cycle.
- **A27. Rust: a body is checked per instance and the results live in the
  one syntax tree.**  KNOWN as design (`doc/PLAN-rust.md:37-38`);
  consequences CONFIRMED: `frontend/rust/check.cpp:59-74` rechecks up to
  eight times when another instance overwrote the results, five places
  build a second `Checker`, and the nodes also carry lowering state (O24).
  Also: the lowering guesses facts the checker knows
  (`lower-control.cpp:538-544` assumes Option is `{None, Some}` and Result
  `{Ok, Err}` by position, `lower-arithmetic.cpp:338` method positions:
  the one place that could be silently wrong rather than refused), and
  core items are found by plain name instead of lang item
  (`program.cpp:77-83,118-119`).
- **A28.** A new C builtin is added in six to nine places, and the comment
  that documents the route names files that no longer exist
  (`include/frontend/c/ccint.h:349-547`,
  `frontend/c/builtins-registry.cpp:35`; the id is a `uint8_t` with 180 of
  255 used).  With D11 that is five tables across C and C++.
- **A29.** 45 environment variables are read by `getenv` outside vtest
  (preprocessor 10, C 10, port 7, codegen 7, driver 6);
  `codegen/unit-emit.cpp:775-781` reads four per translation unit, among
  them `VCC_NOOPT` (A11).  Dead API in the task pool: `task_spawn`,
  `task_wait_idle` (`port/task.cpp:403,433`).  x86-64 links run the arm64
  thunk scan (`ld/link-run.cpp:378-389`).
- **A30.** C++ debug and exception data live in C's declaration-attribute
  record, 208 bytes (`include/frontend/ast.h:69-130`).  Low.

### Largest files and functions

| Lines | File |
|---:|---|
| 13,566 | `include/frontend/cplusplus/sema.h` (sema1; `SemanticAnalysis` is lines 3079-13399) |
| 12,761 | `frontend/cplusplus/sema/expression/constant-evaluation.cpp` (sema1) |
| 5,893 | `frontend/cplusplus/sema/class/class-specifier.cpp` (sema1) |
| 6,801 | `codegen/walk/expression.cpp` (C only) |
| 4,922 | `frontend/cplusplus/sema2/storage/model.cpp` |
| 4,522 | `vir/pass/vectorize.cpp` |
| 4,049 | `frontend/cplusplus/sema2/lower/lowering.cpp` |
| 3,928 | `vir/register-allocation.cpp` |
| 3,717 | `frontend/cplusplus/sema2/syntax/syntax.h` (a header) |
| 3,712 | `codegen/vir/lower-value.cpp` |
| 3,328 | `frontend/cplusplus/sema2/rules/template/instantiation.cpp` |
| 2,710 | `arch/a64/codegen/opt.cpp` |

| Lines | Function or class |
|---:|---|
| 2,040 | `SemanticAnalysis::evaluate_node` (sema1) |
| 1,851 | `class Context` (sema2) |
| 1,501 | `class Lowering` (sema2) |
| 1,496 | `SemanticAnalysis::declare_with_initializer` (sema1) |
| 953 | `Emitter::builtin` (`vir-build/builtin.cpp`, sema1) |
| 744 | `virbuild_asm_operands` (`codegen/vir/lower-asm.cpp:787`) |
| 566 | `parse_insn` (`vir/parse.cpp:1555`) |
| 513 | `Machine::step` (`vir/interpret.cpp:1535`) |
| 423 | `virbuild_classify` (`codegen/vir/lower-call.cpp:117`) |
| 2,684 | `x64_vir_insn_lower` (`arch/x64/vir/instructions.cpp:734`), one switch |
| 1,408 | `x64_function_print` (`arch/x64/codegen/print.cpp:924`) |
| 1,003 | `walk_builtin_emit_t` (`codegen/walk/expression.cpp:4867`) |
| 904 | `a64_vir_insn_lower` (`arch/a64/vir/instructions.cpp:187`) |
| 545 | `codegen_unit_round_emit` (`codegen/unit-emit.cpp:670`) |
| 384 | `Substitution::dependent` (`sema2/rules/template/dependent-substitution.cpp:266`) |
| 372 | `alloc_insn_assign` (`vir/register-allocation.cpp:2658`) |
| 355 | `Substitution::statement` (`sema2/rules/template/statement-substitution.cpp:246`) |

In sema1, 31 functions exceed 500 lines; all die with it.  The
second-pass modules are not in these tables; their largest are
`suite_main` (747 lines) and `run_refs` (773) in vtest, and the driver's
option table.

---

## 3. OWNERSHIP

### High

**O1. The token cache, the directory cache and include answers are never
revalidated in a long-lived process.**  CONFIRMED by the author.
`frontend/lex/lex.cpp:2140` defines `cache_epoch = 1`; it is only ever
loaded (`:2142`).  Readers compare an entry's epoch with it
(`lex.cpp:2569`, `frontend/pp/dircache.cpp:130`,
`frontend/pp/include.cpp:247,423`) and re-`stat` only on a mismatch, so an
entry that was fresh once is fresh for the life of the process.
`lex::cache_flush()` (`lex.cpp:2540`) has no caller outside the fuzz
reference.  Harm: a header rewritten during a build (a generated header,
or an edit between two builds served by one process) keeps its old tokens
and its old "missing" answers.  How much this bites depends on which
processes live across file changes today (`v++ --batch`, `vbuild`'s
in-process prefix compiles); with vccd it was a tested case ("a file
rewritten within a build").  Fix: the build driver advances the epoch at
each point where files may have changed (between edges that generate
headers and edges that read them), or the epoch goes and entries are
checked by a cheap `stat`.

### Medium

**O2. sema2: a failing job `longjmp`s past every owner.**  CONFIRMED
mechanism; extent narrowed by the author.  `common/fail.cpp:36,74`
(`job_fail`, `vbug`) jump to `job_jb`, set in `driver/job.cpp:1228,1257`.
All of sema2's memory is `malloc` freed by destructors
(`include/frontend/cplusplus/owned.h:44-66`), owned by `Analysis::State`
(`frontend/cplusplus/sema2/sema2.cpp:21`); sema2 raises `VBUG` on every
checked subscript and `Optional` read.  A jump skips all of it.  `vbuild`
spawns most commands (`bin/vbuild/build.cpp:710-752`), but the second pass
found that its shared-prefix members compile on threads of the vbuild
process (`bin/vbuild/prefix.cpp:621,634`) and that `vtest` runs thousands
of jobs in-process; so the leak applies to `v++ --batch`, `vtest` and
`vbuild --shared-prefix`.  TODO.md:621 records the same shape for the
preprocessor only.  Fix: O19's cleanup list, or the front end allocates
from the job region the driver resets.

**O3.** Settled by the second pass and raised to high: see O18 and O20.

**O4. The PE linker keeps `-m` from the previous link.**  CONFIRMED
(second pass: it is the only variable of about 70 that the resets miss;
see A22).  `platform/win/pe-options.cpp:34,931-939` set the
file-scope `pe_machine_name`; neither `pe_state_reset`
(`platform/win/pe-linker.cpp:256`) nor `pe_input_reset` clears it, so
every later PE link in the same process fails at
`platform/win/pe-input.cpp:445`.  Fix: clear it in `pe_options_parse`.

**O5. sema2 lowering: per-function state is reset by hand in two places
and balanced by paired statements.**  CONFIRMED.
`sema2/lower/lowering.cpp:340-360` resets 14 members,
`lower/exceptions.cpp:36-59` 19 more; nine others (`jump_targets`,
`case_labels`, `case_base`, `case_next`, `element_positions`, `common`,
`assignment`, `pending_tail`, `switch_mark`) are reset by neither and kept
balanced by push/pop pairs in five files.  A refusal in the middle of a
function leaves them for the next.  Fix: the `FunctionState` struct of A3,
value-initialised per function.

**O6. sema2: mode flags set and restored by hand on shared objects.**
CONFIRMED.  `Substitution` has about 20 public flags
(`rules/template/templates.h:925-1065`); callers toggle them with
`Restore<bool>` or by plain assignment (`instantiation.cpp:2470`, `:2619`,
`:1128`), and one object serves every member of an instantiated class
(`:2255`) and of a local class (`:1357`, where `definition` set for one
member's body stays for the next member's default arguments).
`InitializationRules` has six (`rules/initialization/initialization.h:
315-329`), set after construction at
`rules/expression/pointer-casts.cpp:527,544` and inside
`constructor-call.cpp:920`.  Also by hand: 51 `context.drop_parameters` on
error paths, 29 `DeferredAccessCheck` followed by assignments to
`context.used_by`, `Context` saving its own `current`
(`context/context.cpp:1014`, `:1421`, `:2601`).  Fix: per-call modes as an
options argument; the six initialization flags as const fields of
`InitializedEntity`.

**O7. sema1 prefix mode: reading an entity through the non-const path
forks the record.**  CONFIRMED mechanism (author read
`include/frontend/cplusplus/sema.h:1632-1652`): the non-const
`operator[]` returns `edit_frozen(e)` for any prefix entity whether the
caller writes or not, and the const overload then answers from the
overlay.  SUSPECTED consequence: a `const Entity &` taken before the fork
goes stale, and the overlay grows with what a unit reads.  Settle: grep
for `const Entity &` locals that span a non-const access.  Related,
CONFIRMED: prefix sharing is a hand-kept field list in seven classes
(`sema/entities.cpp:235-767`, 532 lines for 196 arrays and 125 flags;
`TokenStream::share_from` 33 fields; `SourceFiles`, `SyntaxTree`,
`Parser`, `DeclaredNames`, `Lexer`), with nothing that fails when a member
is added and not listed; and all but three tables are cloned, not shared,
per unit.  All of this dies with sema1, but it is what `vbuild` runs
today.

**O8. A kept prefix's preprocessor options live in a `static
thread_local`.**  CONFIRMED mechanism
(`frontend/cplusplus/driver/compile.cpp:1320-1329`: the prefix's context
is pointed at `static thread_local pp::Opts kept`); SUSPECTED harm: a
second prefix kept on the same thread overwrites the first's options, and
the pointer dangles when the thread exits.  `bin/vbuild/prefix.cpp:175,379`
creates threads.  Settle: whether one thread ever keeps two prefixes, and
whether a prefix outlives the thread that kept it.  Fix: the prefix owns
the copy.

**O9. VIR: 38 thread-locals in 24 files beside `vir::Context`, none
swapped by `ContextScope`.**  CONFIRMED.  `vir/vir.cpp:90` swaps the
thread's context so that one function can be built while another is
unfinished (the Rust front end does this:
`frontend/rust/evaluate.cpp:85,313`), but the allocator's, simplifier's,
loop finder's and alias analysis's state is not swapped
(`vir/register-allocation.cpp:57`, `loops.cpp:24`, `pass/simplify.cpp:56`,
`alias.cpp:120`, ...).  Safe today only because the inner functions are
built and interpreted, not optimised.  Related:
`alias::slots_escaping(f)` returns a thread-local buffer that passes keep
while editing (`vir/alias.cpp:118-127`, `pass/load-sink.cpp:242`);
scratch arrays `Context::bs[6..11]` are the dominator builder's work
arrays and passes pick them by number for data held across edits
(`pass/loop-bases.cpp:266,294`, `hoist-loop-values.cpp:303-306`,
`narrow-parameters.cpp:151,173`, `merge-stores.cpp:502`).  Fix: one
registry of per-thread VIR state (which M1 needs anyway); named scratch
handles instead of indices.

**O10. The lowering writes into the analysis model.**  CONFIRMED.
`sema2/context/context.cpp:25` (`mark_lowering_nonconstant`),
`:1295-1329`, `unit_numbers` (A6), and `ExpressionRecord` is changed after
creation by five more markers (`context/context.h:1146-1158`).  Blocks
any later sharing of an analysed prefix between units.

### Low

- **O11.** sema2: `ConstantView` and `Table::run` hand out raw pointers
  into arrays that grow (`context/evaluation/memory.h:24-32`,
  `storage/table.h:69-80`); no stale use found.  SUSPECTED.  The scratch
  stack's "a frame's span stays readable" discipline is carried by
  comments; a generation counter in checked builds would enforce it.
- **O12.** sema2: staged nodes are an 8-slot ring that nothing guards
  (`context/context.h:1860`).  SUSPECTED.
- **O13.** VIR: `canon` resets the constant table before it can fail
  (`vir/vir.cpp:962` against the promise at `vir.h:1004`); callers give
  the function up, so nothing observes it.
- **O14.** `codegen/vir/pass-table.cpp:1064-1091`: per-unit pass counters
  in a global array keyed by the unit's address; a unit that fails leaves
  its row for the next unit at that address.  Developer option only.
- **O15.** Back ends: hidden parameters in thread-locals.
  `a64_frame_shape` (`arch/a64/codegen/func.cpp:20-27`) is written by
  `a64_function_finish` and read by the epilogue copier and the item
  writer; pass scratch in `arch/a64/codegen/opt.cpp:64,328,616,828,2411,
  2594` is filled by one pass and read by later ones, an unwritten order
  contract; `arch/x64/codegen/lower.cpp:58` returns a `thread_local Record
  sink` for callers to write into.
- **O15a.** Back ends: allocations beside the one failure path.
  CONFIRMED.  Unchecked `calloc`/`realloc`/`strndup` results at
  `codegen/unit-emit.cpp:698-707,850,954,968`,
  `arch/x64/codegen/lower.cpp:25`, `codegen/debug-rows.cpp:45-49,102`;
  `arch/a64/vir/function.cpp:276-279` answers "true" when `malloc` fails.
  `malloc`ed scratch is lost when a callee takes the `longjmp` path
  (`arch/x64/vir/switch.cpp:38`, `arch/x64/codegen/print.cpp:1012`).  Fix:
  function scratch from the job region.
- **O16.** `common/intern.cpp:35,272`: the identifier table is
  process-wide, never reset and bounded: 6,291,456 identifiers and
  256 MiB of copied spellings, and entries point into source mappings
  that must therefore stay.  CONFIRMED (second pass); whether a real
  build reaches the limit is SUSPECTED.  Not in TODO.md.
- **O17.** Rust: see A27 and O24 (second pass).

### Second pass

**O18. A `job_fail` inside `task_parallel_for` either exits the process
or leaves the loop record live on a dead stack.**  high, CONFIRMED (the
author read `port/task.cpp:308-330`, `codegen/unit-emit.cpp:862-870`,
`common/fail.cpp:30-40` and `driver/job.cpp:1228,1257`).  Settles O3.
`common::job_jb` is thread-local and set in one place, on the job's
thread.  Code generation runs all per-function work through
`task_parallel_for`; on a helper thread `job_jb` is null, so any `VBUG`,
`VCHECK` or out-of-memory there is `exit()` of the whole process, which in
`vbuild` and `vtest` is every other job too.  On the caller's own slot the
jump leaves `task_parallel_for` while its stack `TaskLoop`
(`task.cpp:311`) is still linked into the global list and helpers still
run on it; the budget slot is never returned.  Fix: the loop catches a
failure per item (its own `setjmp` per helper, the first failure recorded
and re-raised on the caller after the join).

**O19. There is no cleanup list behind the one failure path.**  high,
CONFIRMED.  `job_fail` is a bare `longjmp`; `driver/job.cpp:1247-1262`
then closes the preprocessor and the job's own buffers.  Lost besides:
code generation's job-region sets (`codegen/unit-emit.cpp:498,686,855,
1242`); the C++ boundary's delta job and its four 16 MB regions
(`driver/job.cpp:374-446,507-528`); the output descriptor whenever
`direct_output` is set, which is what vtest and vbuild pass
(`job.cpp:691-719,1251`); a failed C job's 120 KB `cc::Context` and side
arrays (`frontend/c/translation-unit.cpp:384-387,434`); sema2's model
(O2); the ELF linker's four global symbol mappings on every early
`return 1` (`ld/link-run.cpp:90` against `:529`), and three `calloc`
arrays per object on every link, failed or not (`link-run.cpp:193-202`).
Fix: `job_at_exit(fn, arg)` in `common/fail.h`, run by the driver after
the jump; it replaces three private mechanisms.

Medium, CONFIRMED unless marked:
- **O20. `job_fail` is reached with process-wide mutexes held.**  The
  SIGSEGV handler calls it (`port/reserve.cpp:232`: formatted output, then
  `longjmp`) at any first touch of a reservation, so also inside
  `common/intern.cpp:176,211` under `table_lock`, `port/task.cpp:416`,
  `ld/region.cpp:42`, `codegen/prepass.cpp:710`.  The mutex stays locked
  for every later job.
- **O21. Two live jobs on one thread share `static thread_local`
  storage.**  SUSPECTED.  A C++ job with a prefix or PCH runs a second
  `Job` on the same thread, over `driver/searchpath.cpp:117,148-149`,
  `driver/cmdline.cpp:334` and `driver/pch.cpp:856`; the job's directory
  list holds pointers into buffers the next job frees.  Settle: whether
  the preprocessor's cross-job include caches keep those pointers.
- **O22. C front end failure paths across `longjmp`.**  `recovery_jump`
  (`frontend/c/recovery.cpp:9-14`) jumps through `c->bail`, which for the
  C++ and Rust builder contexts is zeroed and not armed until
  `ast_builder_emit`; `constant_eval_path`
  (`frontend/c/constant-eval.cpp:302`) is a thread-local list of stack
  frames that no jump unwinds; parser state is saved and restored by hand
  around builtin bodies with two fields left out
  (`frontend/c/builtin-body.cpp:187-232`).
- **O23. Process-wide preprocessor tables are fixed-size, never evict, and
  turn the cache off silently when full.**  The header-cache key table has
  65,536 slots and no load cap (`frontend/pp/header-cache-key.cpp:
  117-167`); when the signature table (`:24-58`) is full the header cache
  is switched off without a message; file conversions are not memoized
  (`frontend/pp/include.cpp:109-123`), so a converted header is a new
  immortal file per lookup that no file-keyed cache matches.
- **O24. Rust: one syntax tree, several checkers and a lowering writing
  and reading it re-entrantly** (A27).  The `is_being_made` guard in
  `run_checked` comes after the tree is already rewritten
  (`frontend/rust/lower-statics.cpp:458-476`) and `hidden_type`
  (`check.cpp:803`) has none; a crash from this is SUSPECTED, not shown.
  `Program` state is saved and restored by hand in three different ways
  (`evaluate.cpp:403-429`); `Program::lowering` dangles after lowering
  (`lower.h:50`, `compile.cpp:95`).  Good news: no global or thread-local
  state, and nothing is optimised or register-allocated inside a
  `vir::ContextScope`, which removes the worry in O9 for today's code.
- **O25. Thread-locals as per-job storage, counted.**  157 declarations:
  VIR 38, driver 31, codegen 13, arm64 13, preprocessor 11, C 6, port 5,
  common 5; sema2 and Rust none.  About 280 mutable file-scope statics by
  pattern, `platform/win` the largest with 57.  Scratch job regions keep
  their peak resident memory for the life of the process outside vtest
  (`include/port/job-regions.h:158-169`).

---

## 4. PERF

Compile time unless stated.  n is named in each.

### High

**P1. sema2: finding a hidden declaration walks every hidden declaration
of the scope.**  CONFIRMED (author read
`sema2/context/context.cpp:951-972`).  `hidden_friend`, `hidden_template`
and `hidden_variable` test a (scope, name) filter and then walk
`scopes[target].hidden`, which holds all names together and also every
class and function template specialization, deduction guide, partial
specialization and closure type of the scope
(`rules/template/instantiation.cpp:1655`,
`rules/template/argument-deduction.cpp:1943`, `context/closures.cpp:37`).
Called per friend function of every instantiated class
(`instantiation.cpp:1849-1853`) and per ordinary function declaration
whose name has a hidden declaration
(`rules/declaration/simple-declaration.cpp:1302`).  n = specializations
made so far in one namespace (`std::__1`, `v8::internal`: 10^4 to 10^5);
cost n per instantiated class with a friend `operator==`, `swap` or
`operator<<`: quadratic in the program.  Fix: chain hidden declarations
per name, as visible ones are, and keep specializations (which "no lookup
finds by name") off the list.

**P2. sema2: ranking a braced list to a class runs the whole
initialization, per candidate, per nesting level.**  CONFIRMED double
work (D2); SUSPECTED exponential.  With c candidates taking a class and d
levels of nested braces the innermost list is initialized on the order of
(2c)^d times (`std::map<K, std::vector<std::pair<A, B>>> m = {{k, {{a,
b}}}}`; nlohmann/json initializers).  Each trial also leaves its nodes in
the arena (M5).  Settle: count `list_initialize` entries on a three-level
initializer.  Fix: D2, then a memo per (list node, target type).

**P3. sema2: `$_N` numbering of closures is quadratic per name.**
CONFIRMED (author read `sema2/context/context.cpp:1903-1922`).
`unit_number` is a linear search; `unit_number_in_function` calls it in
its loop condition and walks up the scopes per element.  Reached from the
mangler for every lambda in an ordinary function
(`sema2/lower/mangling.cpp:419`).  n = unnamed entities of the unit
(lambdas: thousands in a large TU).  Fix: number at declaration (A6).

**P4. VIR: every changing pass rebuilds dominators and copies the whole
function.**  KNOWN (`doc/PLAN-vir-incremental-canon.md`: 10% of a V8 TU in
`canon_dominated`, 22k `finish` calls per TU).  Listed because A4 is its
multiplier.

### Medium

- **P5. sema2: virtual table and VTT layouts are rebuilt on every
  question** (`sema2/lower/vtable-layout.h:11` says so).
  `lower/lowering.cpp:639` lays out the whole table per virtual function
  definition to find its thunks (quadratic in a class's virtual
  functions); `:1334` per base with virtual bases, per constructor and
  destructor.  CONFIRMED.  Fix: keep per class.
- **P6. sema2: ABI classification of a class is recomputed, with a heap
  allocation, for every argument, parameter and result**
  (`sema2/lower/objects.cpp:176-228`); linkage likewise (A6);
  `Lowering::symbols_of` is a linear search (KNOWN, TODO R24-12).
  CONFIRMED.  One per-class side table answers all three.
- **P7. sema2: conversion functions of a class are recollected per
  candidate**, with a hierarchy walk, heap arrays and an arena node each
  (`rules/overload/user-conversion.cpp:137-216`); `has_conversions`
  repeats the walk up to four times per operator expression
  (`rules/expression/overloaded-operators.cpp:305-313`).  n = candidates x
  (bases + conversion functions): `os << s` against dozens of
  `operator<<`.  CONFIRMED.  Fix: the list stored with the class when it
  completes.
- **P8. sema2: every name in an instantiated body is looked up by a
  linear scan of the bindings** (`rules/template/instance-bindings.cpp:
  44-57`), called first for every declaration the pattern names, globals
  included; type substitution loses its early exit once one binding
  exists (`type-substitution.cpp:74`).  n = locals of the body x
  references, per instantiation.  CONFIRMED.
- **P9. sema2: every use of any defaulted function allocates and scans
  `comparison_uses`**, which never shrinks
  (`rules/template/instantiation.cpp:186-258`).  CONFIRMED.  Fix: return
  at once unless the function is a comparison.
- **P10. sema2, smaller scans of translation-unit-wide lists.**
  CONFIRMED unless marked.  Overload chains appended by walking to the
  tail, k^2/2 for k overloads of one name
  (`context/context.cpp:578-581`); `function_specialization` copies to the
  heap before its cache lookup, for a reason that no longer holds
  (`rules/template/argument-deduction.cpp:1848`); explicit template
  arguments analysed once per function template of the name
  (`rules/expression/function-call.cpp:1326-1376`); every class or enum
  operator does two lookups and two ADLs before any candidate is rejected
  (`overloaded-operators.cpp:419-502`), and `matched_by_not_equal` does
  not stop at its first match (`:86-94`); constant evaluation scans all
  destroyed-subobject records on every store
  (`context/evaluation/memory.h:96-103`); `enclose_local` scans every
  block-scope type of the unit (`instantiation.cpp:1257`, SUSPECTED size);
  name lookup recomputes the using-directive closure per lookup
  (`rules/basic/name-lookup.cpp:124`, KNOWN in part).
- **P11. VIR: `value_leading_zero_bits` recurses into both operands with
  no memo at depth 24** (`vir/facts.cpp:153-159`, asked per `trunc` by
  `arch/x64/vir/folds.cpp:867`): 2^24 calls on a chain of `x ^= x >> k`
  (bit mixers, hashes).  SUSPECTED.  Settle with 24 such lines and a
  truncation.  Fix: answer from `known_bits_compute` (D13).
- **P12. VIR with `-g`: `Editor::block_restart` scans every debug value
  per block** (`vir/edit.cpp:36-42`; also `:176` and `vir/vir.cpp:445`).
  n = blocks x debug values per changing row: 20k x 30k is 6e8.  The
  records are sorted and the binary search exists (`vir.cpp:858`).
  CONFIRMED.
- **P13. VIR: the inliner recomputes each callee's facts per call site
  and per round**, up to 64 rounds (`vir/inline.cpp:487-548`), and a
  callee measured for inlining is optimised through half the table, thrown
  away and built again (`codegen/vir/build-attempt.cpp:439-465`).  KNOWN
  in part (`doc/PLAN-vir-inline.md:30-40`).
- **P14. sema1: a symbol is made and mangled for every namespace-scope
  function and variable declared**, used or not
  (`frontend/cplusplus/emit/definitions.cpp:1649-1721`); n = declarations
  of every included header.  CONFIRMED mechanism.  Dies with sema1.
- **P15.** Rust trait resolution: see P21 (second pass, confirmed, high).
- **P16. sema2 is not yet faster than sema1.**  KNOWN
  (`doc/PLAN-sema2-migration.md`: Skia 1,209 G instructions against
  1,103 G; TODO R24-129: `<chrono>` 3.71 G against 2.03 G).  P1 and P5 to
  P10 are candidate causes; none was measured.

### Low

- **P16a.** arm64 back end.  CONFIRMED.  Parameter registers are
  recomputed for the whole signature on every parameter query
  (`arch/a64/vir/calling-convention.cpp:333-343`; x86-64 places them
  once); a jump table is found by linear scan three times per table jump
  (`arch/a64/codegen/func.cpp:219-267`; n = switches in one function);
  with `-g` each relaxed `tbz` walks every debug row (`func.cpp:356-361`).
- **P17.** `codegen/vir/lower-memory.cpp:240-280`: the C builder's frame
  slots found by linear scan (n = active slots x frame accesses).
- **P18.** `vir/register-allocation.cpp:2319-2322`: a wrapped stamp
  clears and touches 1 GiB.
- **P19.** sema1: every `#pragma` makes a source-file entry with its own
  `Lexer` held to the end of the unit
  (`frontend/cplusplus/pragmas/pragma-directive.cpp:571-587`); functions
  with conditional temporaries are built twice
  (`vir-build/synthesized.cpp:324-363`).
- **P20.** Generated code, by reading only.  A switch that is not dense
  is a linear compare chain on both targets
  (`arch/a64/vir/switch.cpp:80-121`, `arch/x64/vir/switch.cpp:85-119`);
  SUSPECTED, settled by whether a VIR pass always splits a sparse switch
  into a tree first.  x86-64 dense switch copies the selector and
  materialises the low bound in a register where `lea`/`sub $imm` would do
  (`arch/x64/vir/switch.cpp:52-64`); arm64 saves d8-d15 around `setjmp`
  as `fmov` + `str` pairs instead of `stp`
  (`arch/a64/vir/returns-and-jumps.cpp:16-35`).  The instruction-selection
  files were not read, so redundant moves, addressing modes and x86-64
  peepholes are not judged.

### Second pass

**P21. Rust: nothing in trait resolution is memoised.**  high, CONFIRMED.
`find_impl` (`frontend/rust/traits.cpp:741-779`) walks every impl of the
trait; `match_impl` (`:658`) converts the self type from syntax again,
resolves the trait path again and checks every bound again.
`implementation_of` (`program.cpp:630`) runs it before the symbol cache at
every trait-method call (`lower.cpp:179`); `signature_of` (`program.cpp:
596`) reconverts from syntax on more than 30 call paths; `find_method`
(`check-calls.cpp:500`) makes up to ten passes over every function of
that name.  n = impls of a trait x calls.  Invisible with today's
2,000-line stand-in for `core`; with the real one, which is also lexed
and parsed again for every crate (`compile.cpp:49-51`), it will dominate.
Fix: a table keyed by (trait, self type) holding the chosen impl.

**P22. The PE and Mach-O linkers are entirely single-threaded**, against
the project's goal.  high, CONFIRMED (no use of the task pool in
`platform/win/pe-*.cpp` or `platform/darwin/macho-linker.cpp`).

Medium, CONFIRMED unless marked:
- **P23.** ELF linker: every member of every lazy archive is fully
  validated and copied, sequentially, on the main thread
  (`ld/lazy-archive.cpp:64-107`); Mach-O archive resolution is a triple
  loop with `strcmp` (`platform/darwin/macho-linker.cpp:1147-1173`);
  x86-64 links walk every code relocation twice for arm64 thunks
  (`ld/link-run.cpp:378-389`).
- **P24.** vbuild: each dirtiness check copies the edge's dependency
  vector, about 1,500 strings for a V8 unit, and hashes each path again
  (`bin/vbuild/build.cpp:955,964`); the whole log is rewritten after every
  build (`:1245`, `:460-483`) and loaded twice when the manifest
  regenerates (`bin/vbuild/main.cpp:612-631`).
- **P25.** Preprocessor and C front end: `__has_builtin` is a linear
  `strcmp` scan of the builtin table
  (`frontend/c/builtins-registry.cpp:1736-1751`); location to line walks
  every line mark (`frontend/pp/source-map.cpp:52-55`; n up to 65,536 for
  preprocessed input); the include-guard check walks every file entry
  under `-E`, `-H` or `-Wunused-macros` (`frontend/pp/include.cpp:
  579-594`); signature interning is a linear scan under a global mutex
  per search directory per unit (`frontend/pp/header-cache-key.cpp:29-58`).
- **P26.** Every C++ front-end allocation increments one process-wide
  atomic for a statistic (`include/frontend/cplusplus/owned.h:44-66`):
  a shared cache line between all compiling threads.  Cost not measured.

---

## 5. MEMORY

### High

**M1. VIR reserves every per-thread array at the format's limit and never
gives anything back.**  CONFIRMED that no file under `vir/` or
`codegen/vir/` calls `port::vaddress_drop`; the totals are sums from the
code, not measured.  Arrays are sized for 2^28 instructions and 2^24
blocks: about 19 GiB for `vir::Context` (`vir/vir.cpp:42-86`), about
110 GiB for the register allocator (`vir/register-allocation.cpp:121-235`),
about 60 GiB for the simplifier (`vir/pass/simplify.cpp:63-102`), 30 GiB
or more in other passes: over 200 GiB of address space per compiling
thread.  Add the object output: about 72 GiB per thread (3 x 4 GiB + 3 x
16 GiB at `codegen/unit-emit.cpp:511-526`, two 4 GiB text buffers at
`:1105-1134`, 4 GiB at `arch/a64/codegen/obj.cpp:798-803`), and about
6 GiB per worker context, up to 64 contexts (`unit-emit.cpp:120-185`,
including arm64's record buffer for x86-64 units, A12a).  Pages are mapped where touched, so what
matters in practice is resident memory: a thread that once compiled a
function of n instructions keeps an estimated 0.3 to 0.5 KB x n resident
(the allocator alone touches about 130 bytes per value) for the life of
the process: 300 to 500 MB per thread after one 1M-instruction function
(the size TODO R24-13 quotes).  Against the stated goal (reservations and
use at most clang's).  The same holds for arm64's record passes: thirteen
`malloc`ed arrays of about 170 bytes per record of the largest function
seen, per thread, never shrunk (`arch/a64/codegen/opt.cpp:342-388`).
SUSPECTED: with `port/task.cpp:35` allowing 512
threads, 512 x 270 GiB exceeds the 47-bit user address space.  Settle:
how many task threads run code generation at high `-j`, and what
`vaddress_reserve` does when address space runs out.  Fix: register the
arrays in one list per thread; after a function above a threshold, drop
each past a keep size, as `include/port/job-regions.h:168` does for job
regions.

### Medium

- **M2. sema1's `Entity` is about 120 bytes with no `static_assert`**
  (`include/frontend/cplusplus/sema.h:1072-1490`: 19 scalars and 75 flag
  bits), for more than a million records in a large unit by its own
  comment; `EntityDetails` is about 350 bytes, allocated whole on the
  first write of any member, and holds layout facts every class and data
  member sets (SUSPECTED that it is common, against its "rarely set"
  comment).  `SemanticAnalysis` keeps 196 growable arrays for the unit's
  life.  KNOWN direction (splitting `entity`).  Dies with sema1.
- **M3. sema2: nothing a failed or speculative analysis made is given
  back.**  CONFIRMED.  The only truncation of a storage table is
  `parameters` (`sema2/context/context.cpp:779`).  Expressions,
  statements, scopes, declarations and specialization records from failed
  substitutions, non-viable candidates, deduction attempts and trials
  under a trap stay to the end of the unit and through lowering.  A
  function specialization is declared before the last checks that can
  still fail the deduction (`rules/template/argument-deduction.cpp:
  1943-1982`), and is made again on the next attempt.  Not measured
  anywhere.  Fix: a mark/release on the tables around a trial whose result
  is discarded; run the checks before declaring.
- **M4. sema2 record sizes.**  A type alias costs about 112 bytes of
  which 8 are its type (`context/context.cpp:2057-2065`, a whole
  `VariableRecord`), and member typedefs are declared again per class
  template specialization.  `FunctionRecord` is about 176 bytes with no
  size assert and stores its parameter header twice
  (`storage/storage.h:1157-1280`).  `ScopeRecord` is 48 bytes for every
  block, 16 of them only used by namespaces and classes.  Named template
  parameters are stored twice at 64 bytes.  Asserted and fine:
  `ExpressionRecord` <= 36, `StatementRecord` <= 24, `CompoundTypeRecord`
  16, `ClassRecord` <= 160 (`storage/invariants.cpp:80-88`; the plan
  quotes older, smaller numbers).  CONFIRMED by count.
- **M5. sema2: speculative trials leave their nodes in the arena**: a
  `MemberCall` per conversion-function candidate
  (`rules/overload/user-conversion.cpp:131`), a braced-list node per
  ranking, whole trial initializations (P2).  CONFIRMED.
- **M6. C++ tokens: an 88-byte `LiteralValue` for every `0`, `1` and
  `true`** (`include/frontend/cplusplus/cplusplus.h:691-714`); narrow
  string literals stored as 32-bit code units (`cplusplus.h:943`); every
  token's spelling kept a second time (D10).  `Token` itself is 16 bytes
  (asserted), `SyntaxNode` 20 + 4 per child: about 29 bytes per token
  before nodes.  CONFIRMED.  Both analyses read these.
- **M7. Recursion without a stack guard.**  SUSPECTED each; a deep input
  settles it.  sema2 `StatementRules::statement`
  (`rules/statement/statement.cpp:25`, a 134-line visitor frame, no
  guard in `statement/`); sema2 `Substitution::expression`, `statement`,
  `dependent`, `type` (277 to 384 lines each, no guard of their own; a
  second copy of the depth check at `instantiation.cpp:859` has lost its
  guard); the parser in `ptr_declarator` and `namespace_definition`; the
  VIR interpreter, which recurses natively to 2000 interpreted calls
  through a 513-line `step` and `calloc`s a value array per call
  (`vir/interpret.cpp:2232-2300`), and runs user recursion for the Rust
  front end.
- **M8.** Rust records and scratch: see M14 (second pass, confirmed).

### Low

- **M9.** VIR: `extra` only grows through the pipeline (SUSPECTED;
  `vir/vir.cpp:606-640`); the allocator and the inliner `malloc` per
  function beside their reservations, and two of those sites return
  quietly on failure instead of failing the job
  (`vir/register-allocation.cpp:3415`, `:3624`), so generated code can
  depend on whether memory was short.
- **M10.** sema2: `found_together` grows by one run per merged lookup,
  never deduplicated (`context/context.cpp:632`); work lists of the whole
  unit (`used_instantiations`, `comparison_uses`, `kept_specializations`,
  `local_types`) are never trimmed; dense per-declaration side tables in
  the lowering (32 bytes x declarations of address space for bit-field
  units, `lower/lowering.h:988-991`); statistics cover 22 of about 100
  tables (`context/statistics.cpp:96-135`), so growth elsewhere is
  invisible to `-fcxx-sema2-statistics`.
- **M11.** VIR records are fine: `Insn` 16 bytes, `Block` 36 (of which 2
  unused), `Slot` 24, `DebugValue` 32.  Machine records are 16 bytes on
  both targets.  Large by-value state: `WalkState` about 190 KiB
  (`codegen/walk/walk.h:107-250`), `CodegenEhLsda` about 11 KiB embedded
  in every context and `memset` per function
  (`arch/a64/vir/function.cpp:552`), `A64VirContext` about 14.6 KiB on the
  stack.

### Second pass

**M12. Every translation unit adds immortal memory to the 16 GB shared
preprocessor region.**  high, CONFIRMED mechanism (author read
`frontend/pp/translation-unit.cpp:115-122`, `frontend/pp/macro.cpp:
322-336`, `frontend/pp/file.cpp:36-44`); the size is the reviewer's
estimate.  `shared_allocate` is a process-wide bump pointer with no free.
Per unit it receives a copy of the `<built-in>` text (predefines, `-D`,
`-include`) with no lookup by content, a new skeleton for it
(`file.cpp:140-201`), and for C++ every predefined and main-file macro
(`macro.cpp:327`: `shared = site || p->options->cxx`).  Roughly 100 to
200 KB per unit; at 16 GB every later job fails with "preprocessor memory
full".  That is on the order of 100,000 units in one process: far for a
batch, reachable for anything long-lived, and resident memory grows all
the way.  Fix: intern the predefine text by hash and keep its file and
skeleton with it.

Medium, CONFIRMED unless marked:
- **M13. Reservations outside VIR.**  24 GB of address space per
  concurrent C unit in 22 regions (`frontend/c/translation-unit.cpp:
  68-112`); about 11 GB per assembler thread (`obj/obj.cpp:12-58`,
  `as/as.cpp:1093-1103`); the header cache's default budget is 8 GB with
  no eviction, only "stop storing" (`frontend/pp/next-token.cpp:15-23`);
  the ELF linker's global table is sized by references, four arrays wide,
  about 5 GB for a V8-size link (`ld/input-load.cpp:139-161`).
- **M14. Rust: the unit's `Pool` is the scratch memory of every query.**
  A `Type` of about 190 bytes is allocated per inference variable per
  `match_impl` attempt, plus argument lists and locals per check, freed
  only when the crate ends (`frontend/rust/syntax.h:70-109`).  Records:
  `Token` 80 bytes, `Expression` about 370 to 384, `Type` about 190,
  `Pattern` about 176.  Supersedes M8.
- **M15. vbuild's log holds every dependency path once per output**:
  V8-size is about 3.3 M strings, an estimated 400 MB of heap and a
  260 MB log file (`bin/vbuild/build.cpp:1038`).
- **M16. C records.**  `Sym` 104 bytes, `Attrs` 208, `cc::Context` about
  120 KB.  `p->files` is reserved for 2^20 entries and appended without a
  bound check (`frontend/pp/include.cpp:528,536,655`).

---

## 6. Correctness bugs met on the way

Not hunted.  None was run.

**B1. arm64: the epilogue copied to an early return or sibling call does
not restore q8-q15.**  high, CONFIRMED by reading (author read the
function and its one caller).  `arch/a64/codegen/func.cpp:386-499`
(`a64_tail_expand`) builds the copied epilogue from the x-register pairs
only; the vector pairs saved when `preserve_all` is set or an inline asm
clobbers d8-d15 (`:603-608`, set from VIR at
`arch/a64/vir/function.cpp:623`) are restored only by the shared epilogue
at the end (`:888-891`).  The call at `:655` is unconditional.  A function
with such saves and an early `return` or a sibling call returns with the
caller's d8-d15 changed.  Not traced: whether something upstream keeps
tail records out of such functions.  Smallest fix: no duplicated epilogue
and no sibling expansion when `vector_save_bytes != 0`.  Needs a test
(`asm` clobbering d8 plus an early return, `-O2`).

**B2. arm64 lowering fails through a jump buffer whose frame has
returned.**  high, CONFIRMED by reading.
`arch/a64/vir/function.cpp:556-557` calls `a64_vir_fail` (a `longjmp` to
`e->bail_jump`, `arch/a64/vir/moves.cpp:15`) nine lines before the
lowering's own `VSETJMP` at `:566`.  At that point the buffer was last set
by the walker (`codegen/walk/statement.cpp:2645`) or by
`virbuild_prebuilt_function` (`codegen/vir/build-attempt.cpp:503`), both
of which have returned before `virbuild_function_try` calls the lowering
(`build-attempt.cpp:627-630`).  Trigger: a function with exception
handling compiled without unwind tables, or for arm64 Darwin.  Same
shape: `codegen/walk/statement.cpp:2644` calls `Target::op_begin` before
the `VSETJMP` at `:2645`.  Fix: one `setjmp` in `virbuild_function_try`
that covers the lowering (D4).

**B3. PE linker: `-m` persists across links in one process.**  medium;
see O4.

**B4. VIR: `alias::integer_constant` reads `i32 -1` as 4294967295.**
medium; CONFIRMED divergence from four private readers and from
`doc/SPEC-vir.md:233` (an i32 constant has `c` = 0), SUSPECTED effect.
Callers that take an i32 through it: `vir/pass/delete-loops.cpp:223`
(`advances`) and `:386` (`step != 1 && step != -1`), `step-compare.cpp:50`,
`unroll-branches.cpp`.  As far as read the result is missed
optimisations on down-counting `int` loops, not wrong code; the sign of
`step` is also used at `delete-loops.cpp:232-256`, which was not followed
to the end.  Settle: a down-counting `int` loop through `delete-loops`.

**B5. Microsoft-ABI target: what the Microsoft mangler refuses is named
by the Itanium mangler.**  KNOWN (TODO R24-36).

Low, each SUSPECTED and settled by the question in its notes:
- sema2 `viable_by_count` keeps only the last parameter's pack flag
  (`rules/overload/overload-resolution.cpp:38-41`).
- sema2 `explicit_of` substitutes an ill-formed condition twice, so its
  side effects (specializations, closure numbers) happen twice
  (`rules/template/instantiation.cpp:2472-2481`).
- sema2: a compound type's cached `dependent` bit is not updated when its
  enumeration becomes dependent later (`storage/type-interner.h:115-150`).
- sema2: stale default arguments in a template parameter's own
  declaration record (`context/context.cpp:1473`, `:1652`).
- sema1: a type name more than 16 regions away is not found by the
  parser (A19).
- `include/port/tree.h:54`: `tree_remove` builds the child path with an
  unchecked `snprintf` into 4096 bytes; `include/host-posix/host/file.h:
  328`: `file_write_chunks`, now B6.

### Second pass

Medium, each CONFIRMED by reading unless marked; none was run.
- **B6. `file_write_chunks` reports success after a short write.**
  `include/host-posix/host/file.h:303-333`: after a partial `writev` the
  rest of the cut chunk is written with one bare `write`, and only a
  negative result is an error.  Its caller is the code generator's object
  output, so a short write is a truncated object with exit status 0.
- **B7. Mach-O links can be sent to the ELF linker.**
  `ld/macho-probe.cpp:13-18` skips one value after `-o`, `-T`, `-arch`,
  `-L` and `-syslibroot` only; `-platform_version` takes three, so its
  first value is taken for the first input file (author read it).
- **B8. `-MT` or `-MQ` as the last word crashes the driver.**
  `driver/cmdline.cpp:1987-1996` calls a handler-stored separate option
  with a null value; `handle_dep_target` (`:332-350`) dereferences it.
- **B9. A vcc PCH replays `-isystem DIR`, `-I DIR`, `-D X`, `--sysroot
  DIR` without the value** (`driver/pch.cpp:164-196`, `:801-802`).
- **B10. A wide-character merge section without a final terminator is
  read past its end** (`ld/string-merge.cpp:55-63`: the search for the
  zero element has no bound; author read it).  Mach-O archive members
  past 256 are dropped without a message
  (`platform/darwin/macho-linker.cpp:1193-1195`).  The assembler recurses
  without bound on `{vex}`, `rep` and `lock` prefixes (`as/as.cpp:981`,
  `arch/x64/as/asm.cpp:1306,1321`).
- **B11. vtest: `check.h` promises that UNSUPPORTED fails the run, and
  the code passes it.**  `bin/vtest/check.h:24` against
  `bin/vtest/check.cpp:332-336,388`: a run in which every case is
  unsupported exits 0.
- **B12. vtest: an `xfail` without a stage covers crashes and timeouts**
  (`bin/vtest/suite.cpp:60-65`), so an expected wrong output that turns
  into a compiler crash or a hang stays XFAIL.
- **B13. The 32-bit source location space overflows silently.**
  `frontend/pp/include.cpp:530,548,661` advance `next_location_base` by
  each entered file's size with no check; reach SUSPECTED (a unit that
  enters more than 4 GB of text, counting re-entries).
- **B14. vbuild** (SUSPECTED both): any `*-gcc`, `*-g++` or `*-cc`
  command is replaced by vbuild's host compiler with no target derived
  from the name (`bin/vbuild/build.cpp:200-213`); the link depfile lists
  `-Wl,-rpath,DIR` operands as dependencies (`bin/vbuild/link.cpp:
  177-213`).

Low: Rust reports a `transmute` size mismatch at the intrinsic's
declaration and "array too big" at location 0
(`frontend/rust/lower-calls.cpp:387`, `layout.cpp:196`);
`translation_unit_run` does not check its `malloc`
(`frontend/c/translation-unit.cpp:434`); `tree_remove` is used only by
vtest; Mach-O load commands are read before their size is checked.

---

## Per module: state, and what was read

**sema2 rules: expression, overload, conversion, initialization,
statement** (41k lines; about 13k read in full: overload's core,
`initialization.{h,cpp}`, `constructor-call.cpp`, `expressions.h`,
`function-call.cpp`, `overloaded-operators.cpp`; the rest sampled).
Clean in the small.  The weak point is between overload resolution and
initialization: conversions decided twice, mode flags, selection with side
effects.  Not read: `conversion/*.cpp`, aggregate and list initialization,
built-in candidates, nearly all of `statement/`, most small expression
files.

**sema2 rules: declaration, class, template, basic, exception, module**
(about 60k lines; `instantiation.cpp`, `templates.h`,
`argument-deduction.cpp`, `class-specifier.cpp` and the lookup files read,
the rest by grep).  The specialization cache is a proper hash table and
the dangling-reference hazards are designed out.  The problems are state
(A3, A7, O6), linear scans of unit-wide lists (P1, P8 to P10) and three
drifted sequences (D8).  Not read: most of `declaration/`, six files of
`class/`, seven of `template/`, three of `basic/`; `exception/` and
`module/` by their heads only.

**sema2 core: lower, context, storage, model, syntax** (76k lines; the
storage tables, handles, the context and the lowering entry points read;
most of `lower/` not).  Storage is sound: asserted record sizes, typed
indices, no reservations beyond doubling.  `Context` and `Lowering` are
the two objects everything goes through (A3), and the lowering answers
per-class and per-declaration questions by recomputing (P3, P5, P6).  Not
read: most of `lower/` (builtins, vectors, wide, atomic, complex, asm,
static storage, type information, most of mangling), `context/evaluation/`
except memory, most of `storage/model.cpp`.

**sema1** (146k lines; about 300 lines of bodies sampled, the rest by
structure, grep and the port inventory in `scripts/data/sema2-port.tsv`).
Reviewed as a migration question, not line by line.  It is still the
analysis for most command lines (A1) and about 205k lines die with it, but
three small files and the parser's branches must move first (A5).  Its
internal style problems (thread-local ambient analysis, raw
`EntityIndex`, 31 functions over 500 lines, one 96k-line call cycle) are
KNOWN and die with it; they are not listed.

**C++ front end around the analyses: parser, lexer, emit, vir-build, abi,
dump, driver** (75k lines; the driver, `emit`'s `translation_unit`, the
token and syntax records and the prefix code read; about 17k of 21k parser
lines, 16k of 18k `vir-build` lines, most of the manglers and both
layouts not read).  The parser's records are small and failed tentative
parses are truncated.  The remains of the C++ preprocessor (D10) and the
prefix machinery (O7, O8) are the findings.  The `emit`/`sema2/lower`
pairing is established file by file, not function by function.

**VIR and its builder** (`vir/`, `include/vir/`, `codegen/vir/`: 72k
lines; `vir.h`, `vir.cpp`, `edit.cpp`, the pass list and table,
`pipeline.cpp`, `inline.cpp`, the allocator's data structures and several
passes read; the parser, printer, verifier, most pass bodies, the
allocator's main loop and the builder's `lower-*.cpp` not).  The format is
good.  The pipeline's shape (A4), the reservations (M1) and helpers
written per pass (D5 to D7, D13, D14) are the findings.  The pre-IR that
`AGENTS.md` describes in `codegen/vir/` is gone.

**Back ends and shared code generation** (`arch/*/vir`, `arch/*/codegen`,
`codegen/` without `vir/`: 68k lines; about 9.5k read in full:
`codegen-internal.h`, `unit-emit.cpp`, arm64 `func.cpp`, both
`vir/function.cpp` and `switch.cpp`).  Two bugs by reading (B1, B2), the
duplicated function-level steps (D4, D11a), a shared context that is
really arm64's (A12a), reservations (M1).  Not read: the instruction-selection files of
both targets, the x86-64 SIMD and peephole files, most of arm64 `opt.cpp`
and both printers and encoders, the walker bodies, `prepass.cpp`,
`data-objects.cpp`, the debug-info and EH-table writers.  So address
folding, debug-info hooks and generated-code quality are **not judged**.

**Second pass.**  The five modules below were reviewed after the first
commit of this report.

**Rust front end** (`frontend/rust/`, 26k lines; the checker, traits,
program, names, lowering, evaluation, statics read in large part; the
lexer, the parser files, the macro files, `check-closures.cpp`,
`exhaustive.cpp` and `prelude.cpp` by grep only).  Clean on the house
rules: no global or thread-local state, no `?:`, no allocating
containers, layering clean but for the C++ front end's container header
(A23).  It refuses rather than guesses, with one exception (A27).  The
findings are about scale: nothing is cached (P21), the pool is scratch
(M14), and results live in the one tree (A27, O24).  None of it shows
with today's small `core`.

**C front end, preprocessor, lexer** (79k lines; the internal headers,
the lexer's cache half, the include, file, translation-unit and
header-cache-key files read; the C semantic files, macro expansion
bodies, most of the header cache, the lexer's SIMD half and all of
`diag/` by grep only).  The preprocessor's process-wide state is the
subject: memory that is never reclaimed (M12), caches that are never
revalidated (O1) or evicted (O23).  Constant folding does go through
`common/`.  The C parser and sema were not read as code.

**Driver and tools** (`driver/` and `bin/vbuild` read in full; of
vtest's 64k lines only `check.*`, `fixture.*`, `collect.cpp` and
`collector.cpp`, the rest sampled or unread; virtest, virprove, viralloc
by size only; the build files read, test lists by grep).  The driver's
job boundary is not clean on failure (O19, O21) and its option knowledge
is spread out (D19).  vbuild is a separate kind of program (A13) that
nothing builds or tests.  vtest carries the exception lists the rules
forbid (A21).

**Assembler, object writers, linkers, runtime** (about 60k lines; the
internal headers, `ld/`'s input, resolution, merge, GC and run files,
the PE linker's core and the Mach-O linker's input side read; the linker
script evaluator, eh-frame, dynamic sections, relocation scan and apply,
most of `as/`, the encoders, the COFF and Mach-O writers and nearly all
of `runtime/` not).  The ELF linker is in good order (`ld_context`,
checked input, a thin wrapper on the task pool).  The PE and Mach-O
linkers are older in style: globals, private everything, single-threaded
(D18, A22, P22).  Input validation was sampled, not audited.

**`common/`, `port/`, host shims, and the cross-module view** (the core
headers, `task.cpp`, `reserve.cpp`, `fault.cpp`, `intern.cpp`, `fail.cpp`
read; softfloat, bigint, constant arithmetic, the digests, the archive
reader, most of host-posix and nearly all of host-windows not).  The
layer itself is small and sound; what is missing is around it: a typed
container and map to share (A23, D17) and a cleanup list behind the
failure path (O18 to O20).  Counts in D17 and O25 are by pattern and miss
anonymous-namespace variables.

Also not covered by anyone: `src/diag/` bodies, `src/headers/`,
`src/tools/`, `src/scripts/` and `packages/` beyond a listing,
`src/test/`.

The reviewers' working notes (file:line detail for every item, and the
low-severity items left out here) are in
[review-repo-2026-12-25/](review-repo-2026-12-25/) (files 01 to 07 and
13 to 17).
