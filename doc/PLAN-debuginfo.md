# Debug information: functions, types, variables

Open steps with an issue: [#2107](https://github.com/jdahlin/vroom/issues/2107).

`-g` writes line tables (`codegen/debug-rows.cpp`, the assembler) and one
compile unit (`codegen/debug-unit.cpp`).  This plan adds what a debugger needs
to name functions and print variables, one pull request per step.  **Status (2026-12-24)**: D1-D6 done, D7-D10 open.  ELF,
COFF and Mach-O.  In Mach-O a reference between debug sections is an offset the
assembler writes, and the DWARF stays in the objects: vlink's symbol table has a
debug map that leads lldb and dsymutil there (`platform/darwin/macho-debug-map.h`).

## Decision (2026-11-28)

`-O0` keeps every local and parameter in memory, as clang does, with or without
`-g` (so `-g` still does not change the code).  Today `-O0` keeps some in
registers; D3 changes that and measures run time and compile time.

## Steps

- **D1, functions** (done): a `DW_TAG_subprogram` per function emitted, with
  name, linkage name (C++), address range and external.  C++ units are
  `DW_LANG_C_plus_plus_14`.  Left: `DW_AT_decl_file`/`decl_line`,
  `DW_AT_frame_base` (D3), scopes for C++ names (D4); COFF weak functions
  (C++ inline ones too) have no entry.
- **D2, C types** (done): a C function's result, parameters and the types
  under them: base, `_Complex`, pointer, qualified, atomic, typedef, array,
  struct, union, enum, function (`src/test/debug-info`, `vtest debug-info`).
  Left: a typedef name is kept only where a parameter or member is declared
  with it exactly (not a result's, not under a pointer, array or qualifier:
  the AST's types are canonical); `_BitInt` and scalable types are
  `DW_TAG_unspecified_type`.  C++ functions have no types yet (D4).
- **D3a, locals in memory at -O0** (done): VIR pins the slot of a named local
  or parameter.  x86-64, SQLite amalgamation, `-O0`, against D2: compiler
  instructions 3.85 G -> 2.96 G, text 1457 kB -> 1187 kB; speedtest1
  (`--size 20 :memory:`) instructions executed +2.5 % (task clock too noisy
  to say).
- **D3b, variables** (done for C): globals, parameters and locals of C
  functions at `-O0` (`codegen/debug-frame.cpp`, `DW_OP_fbreg`);
  `vtest debug-values` prints them.  Left: lexical blocks (locals are the
  function's, so a shadowed name is ambiguous); no location for VLAs, arm64
  locals aligned over 16, parameters passed by reference (arm64) or left in
  the caller's frame, and x86-64 frames without a frame pointer; thread-local
  and function-local static variables; C++ (D4).
- **D4a, C++ variables** (done): the C entries for C++ too: parameters,
  `this`, locals and globals at `-O0`; classes with members, base classes
  (`DW_TAG_inheritance`) and references.
- **D4f, from sema** (done, 2026-12-25): sema's lowering tells the same
  symbol table of C++ (`sema/lower/debug-information.cpp`): line rows, lexical
  blocks, parameters, `this`, locals, globals, classes, enumerations,
  closures (members named by what they capture), `nodebug`.  Every variable
  is in memory at `-O0`, with or without `-g` (the decision above).
  Stockfish, x86-64, `-O0`: `.text` 748 kB -> 940 kB (clang++ 947 kB),
  `bench 16 1 5` 10.4 G -> 12.5 G instructions (clang++ 11.9 G), compiling
  +0.3 %; `-g` adds 2.6 % at `-O0` and 2.9 % at `-O2` (more where a unit
  uses much of the library: 11 % and 17 % measured), `.debug_info` at `-O0`
  2.26 MB (clang++ 1.94 MB).  Left: a pointer to member is an integer or a
  pair of words, `std::nullptr_t` a `void *`, `char16_t` its underlying type, structured
  bindings (#2043).  `vtest dwarf` compares C++ code with and without `-g`
  at `-O0` to `-O2` too: the inliner once counted a caller's size
  differently with debug values (`Editor::rename` moves them now).
- **D4b, C++ names** (done): namespaces as `DW_TAG_namespace` around
  functions, globals and classes; a class's name with its template arguments
  (types, integers and packs of them; other arguments are `?`) and the
  classes around it.
- **D4c, enumerations** (done): a variable, field or result of an
  enumeration type, or a pointer, reference or array of one, is described by a
  `DW_TAG_enumeration_type` built for the debugger (code generation still
  sees the underlying type).  Its enumerators are found by scanning every
  entity, once per enumeration.
- **D4d, class members** (done): member functions and static data members
  defined in the unit are declared in their class (object parameter
  artificial), their definitions refer to the declaration.  Members only
  declared or never used here are not listed.
- **D4e, virtual bases** (done): each direct virtual base is a
  `DW_TAG_inheritance` located through the virtual table.  Constructors and
  destructors are no longer listed in their class (their variants made wrong
  declarations); the virtual table pointer is not marked artificial.
- **D6, inlined calls** (done): each call the walker inlines is a
  `DW_TAG_inlined_subroutine` under its caller (nested as the calls are), with
  `DW_AT_call_file`/`call_line`/`call_column` at the callee's name as clang's,
  an abstract `DW_TAG_subprogram` per inlined function (`DW_AT_inline`) as its
  origin, and the line rows its instructions have: low/high pc for one run,
  else a range list.  The walker numbers the calls per function
  (`debug-frame.cpp`); an instruction made in one carries a location id
  `CODEGEN_DEBUG_INLINE_LOCATION | k` through VIR, which the line rows decode.
  At -O0 an inlined call goes in the innermost lexical block around it.
  `vtest debug-info` compares the calls with clang's on programs marked
  inline-frames.  Left: the inlined copies' parameters and locals.
- **D5, optimized code**: location lists at `-O1` and up; until then a
  variable there is optimized out.  VIR keeps a named variable's value
  through its passes (a debug use that is not a use: no pass may keep a value
  alive for it), the allocator says where that value is over which
  instruction ranges, and the unit writes the ranges as a location list
  (`.debug_loclists`, `DW_FORM_loclistx` in DWARF 5; `.debug_loc` in 4), a
  constant as `DW_OP_stack_value`, as clang.  `-g` must still not change the
  code (`vtest dwarf` checks `.text`).  Validation: `vtest debug-values`
  at `-O2` with the values clang's build prints, and a coverage number
  (bytes of each variable's scope with a location, `llvm-dwarfdump
  --statistics`) against clang's.  In five pieces, one pull request each:
  - **D5a, debug values in VIR** (done; SPEC-vir 3.5a, 11.5a, rules G1 and
    G2): a side table of records, not instructions,
    so no use count, "used once" test or pass sees them and `-g` cannot
    change the code (LLVM moved `dbg.value` out of its instruction stream
    for the same reason, and for 4 % of compile time).  A record is
    (instruction it comes before, variable, value or none): from that point
    the variable has that value.  `vir::Editor` carries a copied
    instruction's records to the copy and resolves their values through its
    map; `vir::canon` and `compact` renumber them, move a removed
    instruction's records to the next one kept in its block, and set to none
    a record whose value is gone.  Dead-value removal ignores them.  The
    text form prints them (`dbg 3 = v12`, `= 7:i32`, `= none`) so virtest can
    test passes on them; the verifier checks the value dominates the record.
    A constant is copied into the record, so no constant is kept for a
    debugger.  The editor puts a record whose instruction it dropped right
    after the copy of the instruction before it.  Tests: `src/test/vir`
    `canon/debug-values`, `pass/promote/debug-values`,
    `pass/join-blocks/debug-values{,-edit}`, `bad/G2-*`.  Nothing makes
    records yet (D5b), so no compile changes.
  - **D5a', records kept honest** (done): a lost record is worse than a
    missing one (the debugger shows the value from before), so
    `vir::pass_run` with `checked` (`-fvir-passes=verify`, virtest) fails a
    pass after which a variable that had records has none; it caught the
    editor dropping the records of a block join-blocks copies and then
    drops.  Rules: a record goes with its instruction's copy only inside its
    rebuilt block; an instruction hoisted or cloned elsewhere leaves the
    record where the source assigns (never earlier), and a copy in a block
    not rebuilt gets a copy of the record.  The vectorizer clears (`none`)
    every variable its loop assigns in the blocks it makes.  Left: unroll-two's
    second copy of the body has no record (the variable lags half a round);
    salvaging deleted values as DWARF expressions, once D5e's numbers show
    where values are lost.  Tests: `pass/{hoist-loop-loads,unroll-two,
    vectorize}/debug-values`.
  - **D5b, records made**: where a named local's slot is promoted (VIR's `slot-promotion`), each store
    to the variable's field becomes a record of the stored value, and a
    parameter gets one at the entry.  A variable whose slot is not promoted
    keeps its slot's location, as at `-O0`.
    Status: done.  The walker notes a record at each store to a local and
    at each block parameter its SSA construction adds (`to-vir.cpp`
    places them before the next instruction); a local left in a slot gets a
    `mem $N` record at the entry; `slot-promotion` turns a promoted slot's
    `mem` record into `none` and records each store, zero memset and new
    parameter; `drop-unused-slots` renumbers or drops them.  Speculated code
    (if-conversion, condition-merge's copies) and jump threading leave
    `none` records, so no stale value is shown.  Records are made only for
    the function's own locals (inlined callees' wait for D6's scopes).
    Trivial parameters that canon removes leave redundant records (same
    value twice), harmless.  Verified: C suites at -O1/-O2/-O3 with
    `-g -fvir-passes=verify` (no pass loses a variable), `vcc-dwarf.py`
    (`.text` unchanged with `-g`) on arm64 and x86-64.  Tests:
    `vir-shape/debug-values.c`, `pass/promote/debug-memory`.
  - **D5c, locations after allocation**: a forward dataflow over the
    allocation, as `alloc_check` (SPEC 15.11) already runs to check it,
    gives where each value is (register or spill slot) at each instruction;
    a variable's location runs from a record to the next record of it or
    until its value's register is reused.  A constant value is
    `DW_OP_consts`/`DW_OP_constu`, `DW_OP_stack_value`.
    Status: done.  `vir::debug_locations_build` (`vir/debug-locations.cpp`)
    gives runs `(variable, start, end, location)`, a point being an
    instruction and one of before its edits, the instruction, after it;
    each run lies in one block (D5d joins runs that continue in the next
    block of the layout).  The checker's walk is shared: `alloc_observe`
    runs `alloc_check`'s fixed point and tells an observer the final state
    at each point, so the locations come from the same model that proves
    the allocation right.  A variable's record at a block's entry is the
    one every predecessor agrees on (else no value).  A location moves to
    another register, then the value's spill slot, when the old one stops
    holding the value; constants and memory records keep theirs.  Both
    lowerings build them with `-g` (`V->debug_locations`); nothing writes
    them yet.  Cost, only with `-g`: per point the locations the walk wrote and
    the variables they move; O(variables + registers) per block.
    Test: `vir-alloc/debug-locations.vir` (viralloc prints `; dbg` runs).
    Verified: C suites at -O1/-O2/-O3 with `-g -fvir-passes=verify
    -fvir-check`, vcc-x86 with `-g`, the vcc suite under ASan with `-g`.
  - **D5d, location lists written**: the lowerings put a label where a run
    starts or ends; the unit writes `.debug_loclists` (`DW_LLE_offset_pair`
    from the function's base, `DW_FORM_loclistx`) or, for DWARF 4,
    `.debug_loc`.  A variable with one run over its whole scope gets a
    plain `DW_AT_location`, as clang.
    Status: done.  Marks are rows of the line-row table (`CodegenDebugRow`
    `mark`), so whatever moves records moves them; the driver puts one at
    each run's start and end (a copy of a block laid out at a jump gets
    none), and `codegen_debug_frame_store` joins runs of one location that
    meet.  Locations: `DW_OP_reg*`, `DW_OP_fbreg` (x86-64's rsp frames:
    from the CFA), `DW_OP_consts`+`DW_OP_stack_value`; `DW_LLE_start_end`
    (not offset pairs yet), `.debug_loc` below DWARF 5.  Locals are now
    described at -O1 and up (parameters, scopes, variables without a
    location when optimized out).  A local's records end with its block,
    and a local in memory gets its `mem` record where it is declared (one
    record per local at the entry gave 4.5 million runs on
    `x86_pcmpstr.c`).  Not yet: floating constants, xmm16-31, a plain
    `DW_AT_location` for a variable with one run over its scope, locals of
    inlined calls (D7).  Checked: gdb's values at -O1/-O2 on x86-64
    (`debug-info/optimized.c`, `vtest debug-values`), `vcc-dwarf.py`
    (verify, `.text` unchanged); arm64's values not run under a debugger.
  - **D5e, measured**: coverage, as a unit test and over the suites
    (`vtest debug-coverage`), and compile time.
    Status: done, except running `debug-values.py` at `-O2` with clang -O2's
    availability as the bar.  Unit test (CI): `src/test/debug-coverage`, per
    variable the least part of the function it is located for, x86-64 and
    arm64.  The suites (x86-64, `llvm-dwarfdump --statistics`,
    mean over files, vcc / clang):

    | suite | variables located | parameter bytes | local bytes |
    |---|---|---|---|
    | `test/vcc` | 84 % / 82 % | 59 % / 91 % | 48 % / 67 % |
    | gcc-torture | 80 % / 81 % | 51 % / 92 % | 44 % / 62 % |
    | tcc tests | 73 % / 80 % | 38 % / 95 % | 47 % / 69 % |

    (Not the same variables on both sides: clang describes inlined ones, vcc
    not before D7.)  SQLite's amalgamation, `-O2`: vcc 0.95 s, with `-g`
    2.11 s; peak memory 374 MB / 467 MB (clang: 13.9 s / 12.7 s).

    Gaps found, in order of size: a parameter is lost once its register is
    reused (clang names the entry value, D9, or keeps it in a callee-saved
    register); (fixed) a local folded to a constant had no
    entry, and one assigned again in an inner block got that block's scope; it is
    now registered at its declaration with a constant record; `-g` doubles vcc's
    compile time at `-O2`, not yet profiled.
- **D7, inlined variables** (after D5 and D6): the parameters and locals of
  an inlined copy as `DW_TAG_formal_parameter`/`DW_TAG_variable` under its
  `DW_TAG_inlined_subroutine`, each with `DW_AT_abstract_origin` to the
  abstract subprogram's entry and its own location (list).  The abstract
  subprogram gets the parameters and locals without locations.
- **D8, line-table flags**: `is_stmt` set only on the rows a debugger should
  stop at (clang clears it on a row that goes back to a line already begun,
  and writes line 0 for code of no line, as after a merge),
  `prologue_end` and `epilogue_begin`, as clang's rows at `-O2`.  Today every
  row is a statement.  Compared with clang row by row in `vcc-dwarf.py`
  (flags, not just lines).
- **D9, call sites**: at `-O1` and up a `DW_TAG_call_site` per call
  (`DW_AT_call_return_pc`, `DW_AT_call_origin` or `DW_AT_call_target` for an
  indirect one, `DW_AT_call_tail_call`), `DW_AT_call_all_calls` on the
  subprogram, and `DW_TAG_call_site_parameter` with `DW_AT_call_value` for
  arguments whose value can be recomputed; locations of parameters after
  their register is reused as `DW_OP_entry_value`.  clang writes them on
  x86-64 and arm64 by default (DWARF 4: the `DW_TAG_GNU_call_site` forms, as
  clang's `-gdwarf-4`).  Validation: gdb prints a parameter clobbered before
  a call (`vtest debug-values` case), entries vs clang's.
- **D10, discriminators**: `-fdebug-info-for-profiling` writes
  `DW_LNE_set_discriminator` for code of one line in different blocks or
  copies, as clang (not by default: clang writes none without the flag; gcc
  does).  For sample-based profiles of vcc's own builds.

## Cost of `-g` (x86-64, `-O0`, compiler instructions)

| input | without | with `-g` | object |
|---|---|---|---|
| SQLite amalgamation | 2.97 G | 3.36 G (+13 %) | 1.58 -> 2.18 MB |
| 3000 C++ classes and enums | 1.76 G | 2.53 G (+44 %; 4.48 G before the lookups were indexed) | 1.60 -> 3.1 MB |

## What is left, in order

1. D7, inlined variables; D8, line-table flags; D9, call sites and entry
   values; D10, discriminators.  clang 23 at `-g -O2` writes all but D10 on x86-64
   and arm64.
2. `DW_AT_decl_file`/`decl_line` (the `.file` table is written before the
   unit's entries are known).
3. C++: constructors and destructors in their class, the artificial vtable
   pointer, template arguments of functions, other template arguments (`?`).
4. C: typedef names under a pointer or on a result; vectors, `_BitInt`,
   scalable types.
5. Values that are wrong, not missing: a rewrite that changes what a value means
   without renaming it (`(x + 3) * 5` made `x * 5 + 15`) leaves the variable's
   record on the changed value.
6. A check on Windows, C++ on arm64 under a debugger, and COFF weak functions.

## Lexical blocks

A block that declares something is a `DW_TAG_lexical_block` holding its
variables (`codegen/debug-frame.cpp`).  The walker notes each statement's location in the block it is in; after the
function is printed, a block spans the line rows at its statements'
locations, each such row having a label.  A block whose span meets a
sibling's (code moved, or one source position on two blocks, as from a
macro) gets no entry, and its variables go to the block around it.  Not as
blocks: statement expressions; the range is one span, not `DW_AT_ranges`.

## Validation

`llvm-dwarfdump --verify` (`vtest dwarf`), the entries compared with
clang's; from D3 a scripted debugger session printing values.
