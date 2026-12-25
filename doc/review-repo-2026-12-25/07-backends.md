# Back ends and shared code generation — review notes

Commit 1a884b98a4.  Scope: `src/arch/{a64,x64}/{vir,codegen}/`, `src/codegen/` without `codegen/vir/`,
`src/include/codegen/`, `src/include/arch/`.  Read only; nothing was built or run.  Paths are relative to
the worktree; `src/` is left out where the path starts with `arch/` or `codegen/`.

## Coverage

Line counts (`wc -l`): `arch/x64/vir` 9,804; `arch/x64/codegen` 14,618 (4,588 of them `x86-stencils.inc`);
`arch/a64/vir` 5,258; `arch/a64/codegen` 7,416; `codegen/` without `vir/` 28,739; `include/codegen` 1,180;
`include/arch` 1,206.  About 68,000 lines.

Read in full (about 9,500 lines):
- `codegen/codegen-internal.h` (1,941), `codegen/unit-emit.cpp` (1,283), `codegen/debug-rows.cpp` (169),
  `codegen/rec/record.h`, `rec/slots.h`, `flow/flow.h`, `flow/values.h`, `walk/target.h`, `walk/walk.h` (325),
  `codegen/README.md`
- `arch/a64/codegen/func.cpp` (1,026), `a64-internal.h` (272), `instruction.h` (170), `memory-access.cpp` (225)
- `arch/a64/vir/function.cpp` (658), `lowering-internal.h` (378), `switch.cpp` (124), `returns-and-jumps.cpp` (107)
- `arch/x64/vir/function.cpp` (935), `lowering-internal.h` (371), `switch.cpp` (125)

Sampled (the lines named):
- `arch/a64/codegen/opt.cpp` (2,710): 1-68, 320-620, 1590-1690, 2365-2710
- `arch/a64/codegen/obj.cpp` (1,105): 100-136, 785-830
- `arch/a64/vir/moves.cpp` (412): 8-18, 196-341; `arch/x64/vir/moves.cpp` (1,093): 896-1093
- `arch/a64/vir/calling-convention.cpp` (576): 323-420; `arch/x64/vir/calling-convention.cpp` (584): 236-330;
  the function outline of both
- `arch/x64/codegen/x64-internal.h` (545): 1-330; `lower.cpp` (458): 1-130, 255-458; `print.cpp` (2,333): 1-125,
  924-1075, 1135-1180; `obj.cpp` (609): 1-165
- `codegen/chunk-commit.cpp` (359): 55-100; `codegen/walk/statement.cpp` (2,882): 2590-2720
- outside the module, for callers only: `codegen/vir/build-attempt.cpp` 317-345, 425-640, `codegen/vir/pipeline.cpp`
  130-150, `src/sources.cmake` 49-58
- docs: `TODO.md` (the R24 list), `doc/DECISIONS.md`, `doc/PLAN-x86-vir.md` (status table), `doc/OPTIMIZATION.md` 80-110,
  `doc/CODEGEN-miscompiles.md` 80-100

Not read (only line counts, function outlines or greps):
- `arch/x64/vir/instructions.cpp` (3,419), `folds.cpp` (1,413), `operators.cpp` (1,253), `inline-assembly.cpp`,
  `vector-elements.cpp`
- `arch/x64/codegen/simd.cpp` (2,000), `lane-operations.cpp`, `lane-shuffles.cpp`, `copies.cpp`, `dead.cpp`,
  `effects.cpp`, `abi.cpp`, `abi-win64.cpp`, `asm.cpp`, `eh.cpp`, `vex.cpp`, most of `print.cpp` and `obj.cpp`
- `arch/a64/vir/instructions.cpp` (1,092), `vectors.cpp`, `memory.cpp`, `compares.cpp`, `address-folds.cpp`,
  `calls.cpp`, `inline-assembly.cpp`
- `arch/a64/codegen/print.cpp`, `eh.cpp`, `darwin.cpp`, `asm.cpp`, `abi.cpp`, most of `opt.cpp` and `obj.cpp`
- `codegen/walk/expression.cpp` (6,801) and the rest of `statement.cpp`, `gen/` (function-builder 2,158,
  passing-rules), `prepass.cpp` (1,392), `data-objects.cpp` (1,059), `debug-unit.cpp` (1,981), `debug-frame.cpp`,
  `eh-table.cpp`, `function-output.cpp`, `opt/*`, `rec/*.cpp`, `flow/*.cpp`
- `include/codegen/gen.h` (837), all of `include/arch/`
- `doc/SPEC-vir.md` (lowering sections), `doc/PLAN-debuginfo.md`

So the debug-info hooks, address folding (`a64/vir/address-folds.cpp` against `x64/vir/folds.cpp`), the x86-64
two-address and peephole code, and the walker's bodies are not judged here.

## State of the module

One path is live: front end, VIR, one of two lowerings, machine records, record clean-ups, text or object
items.  The old direct emitter is gone and little is dead (`rec/`, `flow/`, `opt/` and arm64's `opt.cpp` all
have callers).  What the removal left behind is its skeleton: `CodegenContext` is still arm64's emitter state
(arm64's records, frame, tail sites) that x86-64 reserves and ignores, `codegen-internal.h` still describes a
compiler without an IR, and comments in both lowerings still speak of a fallback that no longer exists, so a
refusal in a lowering is now a compile error.  The two lowerings were written as "the same cut" and are: the
function-level steps, switch planning and edge moves exist twice with only the record emission differing.
Address-space reservations are large and per thread, and never released.  The worst finding by reading is in
arm64's duplicated epilogues, which do not restore the saved vector registers.

## DUPLICATION

### [high] [CONFIRMED] The function-level steps of the two lowerings are written twice
`arch/a64/vir/function.cpp` against `arch/x64/vir/function.cpp`, the same step in both:

| Step | arm64 | x86-64 |
|---|---|---|
| is the block before the save point | 62-64 | 17-22 |
| copies of returns before the save point, after the blocks | 146-160 | 165-180 |
| `order_adjust` (identical) | 220-225 | 157-162 |
| address-taken labels as traps after the blocks | 161-181 | 914-920 |
| returns-twice scan | 375-382 | 542-546 |
| 32-bit result (`ret32`) | 396-398 and 524-526 | 874-877 |
| tail calls allowed (`em_tail_caller_ok && !virbuild_tail_call_reason`) | 399-405 and 527-533 | 879-881 |
| allocation failure with its detail | 428-433 | 695-700 |
| allocation check, `debug_locations_build` | 437-441 | 701-706 |
| the `VirbuildLowering` driver record filled | 505-520 | 884-895 |
| `vir_try` and `VSETJMP` | 564-574 | 734-741 |
| builtin `setjmp` forces every callee-saved register | 587-591 | 900-901 |
| spill slots, largest first | 607-611 | 838-842 |
| a label per block | 628-634 | 843-845 |

Harm: about 250 lines twice, and a fix lands in one target only (arm64 computes `ret32` and the tail-call
answer twice in one function, 396-405 and 524-533, walking the function twice for `virbuild_tail_call_reason`).
Both target tables carry the comment "unresolved differences from x86-64 (Q-VIRB-02)" (a64 204-207, x64
195-198); `Q-VIRB-02` is in no document I found.  Smallest fix: a "prepare" step in
`codegen/vir/lowering-driver.cpp` that does the scans, the allocation, its failure report, the check, the
setjmp and the labels, and calls the target for frame layout only.

### [medium] [CONFIRMED] Switch planning twice
`arch/a64/vir/switch.cpp:19-78` (dense table) and `80-121` (compare chain) against
`arch/x64/vir/switch.cpp:49-84` and `85-119`: the same plan (`vir::switch_is_dense`, the table-case loop, the
`low == high` or range chain); only the records differ.  They have already drifted: arm64 honours
`cleanups_disabled` for tables (`switch.cpp:20`), x86-64 does not.  Smallest fix: the plan (table or chain, the
case list) in the shared driver, three target callbacks (table jump, compare-equal, compare-range).

### [medium] [CONFIRMED] Allocator edits and edge moves twice
`arch/a64/vir/moves.cpp:197-224` (`vl_edit`) and `227-341` (`a64_vir_edge_moves_emit`) against
`arch/x64/vir/moves.cpp:921-958` (`vx_edit`) and `970-1024` (`vx_edge_moves`): the same case analysis
(rematerialize, slot to slot, spill, reload, move, exchange).  Also the tail-duplicated goto
(`a64/vir/returns-and-jumps.cpp:63-87`, `x64/vir/moves.cpp:1072-1092`), the block label with copy labels
(a64 `moves.cpp:345`, x64 `moves.cpp:1028`) and the fall-through test (a64 `moves.cpp:364-383`, x64
`moves.cpp:1052-1070`).  Harm: this is where parallel-move bugs live, and each target has its own refusals for
the hard cases (arm64: `vector_spill_move_scratch_taken`, `exchange_with_slot`).  Smallest fix: the case
analysis once in the driver, the target giving `move`, `load`, `store`, `exchange`, `constant`.

### [medium] [CONFIRMED] Two record structs of the same 16 bytes, so the shared passes are untyped
`codegen/rec/record.h` (`Record`, "x86-64 is the only user") and `arch/a64/codegen/instruction.h:157-170`
(`A64Record`): both opcode, size, four register bytes, condition, shift and an 8-byte union.  Because there are
two, the shared record passes take a stride and field offsets and `void *` (`RecordLayout`, `RecordCopyScan`,
`codegen-internal.h:1183-1216`; `arch/x64/codegen/lower.cpp:376-382`, `record_unreachable_remove(..., sizeof(Record),
offsetof(Record, opcode), ...)` at 394-397).  Smallest fix: arm64 uses `Record`; the layout descriptors and
casts go.

### [medium] [CONFIRMED] arm64's prologue and epilogue are written four times
`arch/a64/codegen/func.cpp`: as object items (92-149), as text prologue (753-830), as text epilogue (888-934),
and the epilogue once more as records in `a64_tail_expand` (449-488).  The fourth copy is the one that is wrong
(BUGS, first item).  KNOWN in part: TODO.md R24-90 (pseudo-instructions expanded in the printer and in the
encoder).  Smallest fix: the frame as records in one place, printed and encoded like any other record.

### [low] [CONFIRMED] Lowering scratch has two owners, "fold into the next instruction" state two shapes
arm64 keeps its arrays in a `thread_local A64VirThreadState` (`arch/a64/vir/function.cpp:33`, 14
`vector_reserve` calls at 386-498); x86-64 keeps the same arrays in `VirbuildContext` (`lowering_uses`,
`lowering_edge_labels`, `lowering_slots`, `lowering_spills`, `lowering_labels`, `lowering_layout`; x64
`function.cpp:576-579, 714-733, 848-858`).  Each context also has a set of ad hoc "pending fold" fields reset by
hand at each block (`a64 function.cpp:42-52`: flag_condition, zero_test_register, test_bit, folded_low/high,
chain_*, carry_*, pointer_*, index_*; `x64 function.cpp:30-40`: compare_condition, carry_*, fsetcc_*, memory_*,
scaled_*, big_endian_*, rmw_*, test_*, compare_memory_*, vector_load, high_byte_value).  Fix with the first
finding: the driver owns uses, labels, slots and spills.

### [low] [CONFIRMED] Row appending written three times, one of them checked
`codegen/debug-rows.cpp:95-104` (`codegen_debug_row_add`), `:118-123` (`debug_mark_add`) and the copy for
x86-64 in `arch/x64/codegen/lower.cpp` (about 250-265): grow and append, with three growth rules; only
`debug_mark_add` checks `realloc`.  Fix: one `debug_row_push`.

KNOWN: TODO.md R24-8 (the returns-twice names in four places), R24-16 (`codegen/gen` has several
implementations of atomics and aggregates), R24-90.

## ARCHITECTURE

### Largest files and functions

| File | Lines | | Function (file:line) | Lines (estimate) |
|---|---|---|---|---|
| `codegen/walk/expression.cpp` | 6,801 | | `x64_vir_insn_lower` (`arch/x64/vir/instructions.cpp:734`) | 2,684 |
| `arch/x64/codegen/x86-stencils.inc` (generated) | 4,588 | | `x64_function_print` (`arch/x64/codegen/print.cpp:924`) | 1,408 |
| `arch/x64/vir/instructions.cpp` | 3,419 | | `walk_builtin_emit_t` (`walk/expression.cpp:4867`) | 1,003 |
| `codegen/walk/statement.cpp` | 2,882 | | `a64_vir_insn_lower` (`arch/a64/vir/instructions.cpp:187`) | 904 |
| `arch/a64/codegen/opt.cpp` | 2,710 | | `codegen_unit_round_emit` (`codegen/unit-emit.cpp:670`) | 545 |
| `arch/x64/codegen/print.cpp` | 2,333 | | `x64_vir_function_lower` (`arch/x64/vir/function.cpp:397`) | 535 |
| `codegen/gen/function-builder.cpp` | 2,158 | | `walk_statement_emit_inner_t` (`walk/statement.cpp:1576`) | 507 |
| `arch/x64/codegen/simd.cpp` | 2,000 | | record encoder (`arch/a64/codegen/obj.cpp:137`) | 472 |
| `codegen/debug-unit.cpp` | 1,981 | | `a64_record_print` (`arch/a64/codegen/print.cpp:295`) | 462 |
| `codegen/codegen-internal.h` | 1,941 | | `a64_function_finish` (`arch/a64/codegen/func.cpp:501`) | 457 |
| `arch/x64/vir/folds.cpp` | 1,413 | | record encoder (`arch/x64/codegen/obj.cpp:208`) | 400 |
| `codegen/prepass.cpp` | 1,392 | | vector lowering (`arch/a64/vir/vectors.cpp:43`) | 392 |
| `codegen/unit-emit.cpp` | 1,283 | | `codegen_prepass_node_walk` (`codegen/prepass.cpp:927`) | 387 |
| `arch/x64/vir/operators.cpp` | 1,253 | | `codegen/data-objects.cpp:80` | 342 |
| `arch/a64/codegen/obj.cpp` | 1,105 | | `codegen_data_object_emit` (`codegen/data-objects.cpp:586`) | 341 |
| `arch/x64/vir/moves.cpp` | 1,093 | | `a64_vir_function_lower` (`arch/a64/vir/function.cpp:330`) | 325 |
| `arch/a64/vir/instructions.cpp` | 1,092 | | `walk_value_emit_inner_t` (`walk/expression.cpp:5921`) | 316 |
| `codegen/data-objects.cpp` | 1,059 | | `fold1` (`arch/a64/codegen/opt.cpp:1682`) | 308 |
| `arch/a64/codegen/func.cpp` | 1,026 | | `walk_call_emit_t` (`walk/expression.cpp:3524`) | 288 |
| `arch/x64/codegen/lane-operations.cpp` | 1,000 | | `codegen/debug-unit.cpp:1711` | 269 |
| `arch/x64/vir/function.cpp` | 935 | | `walk_call_inline_t` (`walk/statement.cpp:2334`) | 259 |
| `include/codegen/gen.h` | 837 | | `walk_lvalue_emit_node_t` (`walk/expression.cpp:496`) | 258 |
| `arch/a64/codegen/print.cpp` | 758 | | `walk_atomic_emit_t` (`walk/expression.cpp:4089`) | 253 |

`x64_vir_insn_lower` is one switch of 2,684 lines; `x64_function_print` holds the prologue, every record's
text, the epilogue, Windows SEH, CFI and the text/object item split in one function.

### [high] [CONFIRMED] `CodegenContext` is still arm64's emitter state, and x86-64 pays for it
`codegen/codegen-internal.h` includes `../arch/a64/codegen/instruction.h` and `a64-internal.h` for every user
(lines 119, 1939); `CodegenContext` holds `A64Record *records` (616) and arm64's frame, jump-table and tail-site
fields.  x86-64 keeps its own records in `X64LoweringContext` (`arch/x64/codegen/x64-internal.h:226-290`) with
its own `temporaries_in_use`, frame size and save slots.  For an x86-64 unit `codegen_context_init`
(`codegen/unit-emit.cpp:120-185`, records at 128-131) still reserves the arm64 record buffer, raw text and slot
allocations, and `x64_context_get` adds two more buffers (`lower.cpp:20-34`).  Types named for arm64 serve both
targets: `A64AsmOperand` has the kinds `A64AsmOperandX87 /* VIR, x86-64 */` and
`A64AsmOperandPair /* VIR, x86-64 */` (`codegen-internal.h:1644-1663`).  Harm: nobody can tell which of about
150 fields a target reads; the reset lists are kept by hand (OWNERSHIP).  Smallest fix: split `CodegenContext`
into the shared part and `A64LoweringContext`, as x86-64 already has; reserve only the target's.

### [medium] [CONFIRMED] Comments and names still describe a fallback and a direct emitter
- `codegen/codegen-internal.h:1-54`: "arm64 straight from frontend/c/'s AST.  No IR, no SSA".
- `arch/x64/vir/function.cpp:1-2` ("fall back per function"), `:713` ("a failed lowering retries the walker").
- `codegen/codegen-internal.h:735-736` (`vir_try`: "it makes the function fall back"), `:1700-1703` ("false: emit
  it as before"); "arm64's direct emitter" at 127, 677, 702, 1006, 1556.
- `codegen/vir/build-attempt.cpp:501-502`: "a failure in the passes or the lowering comes back here"; the lowering
  is no longer called under that `VSETJMP` (BUGS, second item).
- `arch/x64/codegen/x64-internal.h:1-15`: temporaries "handed out" from rax..r10, `twoaddr.c`, `print.c`,
  `abi-win64.c`: the walker-era allocation and file names.
- `codegen_context_is_direct(e)` (`print.cpp:1157`) means "object output", not the direct emitter.

Harm: the comments say a refusal is cheap; it is an error now (AGENTS.md: "there is no fallback"; the emitter
went on 2026-12-03, `doc/DECISIONS.md:27`).  Fix: rewrite the header comment of `codegen-internal.h` from
`codegen/README.md`, which is current, and delete the rest.

### [medium] [CONFIRMED] The walker is a template with one instantiation
`codegen/walk/target.h:14` defines the only target, `VirbuildWalkTarget` (80 or so `op_*` constants);
`rg` finds 276 `template <class Target>` in `walk/` (expression 102, statement 40, templates.h 132) and every
call is spelled `walk_x_t<Target>(...)` or `Target::op_x`.  `walk.h:318-325` re-includes `proto.h` "for every
instantiation".  Harm: 13,000 lines carry a parameter that has one value.  KNOWN in direction: TODO.md R24-60
and `doc/DECISIONS.md:31` (C goes onto the shared VIR library, the walker goes); until then nothing needs
doing, but no second target should be added to keep it alive.

### [medium] [CONFIRMED] C++ does not use the walker; a C++ function that reaches it is an error
`codegen/vir/build-attempt.cpp:511-545`: `virbuild_prebuilt_function` first (the function the front end built
through `codegen/gen`'s `FunctionBuilder`; users by file count: `frontend/cplusplus/sema2/lower` 34,
`frontend/cplusplus/vir-build` 4, `frontend/rust` 7), then the walker only if `virbuild_walk_allowed`
(`:320-333`), which refuses any unit `from_ast_builder` with "a C++ function of the C lowering".  So the walker
is C only, and what is in it for C++ is dead: the walker's EH fields are documented as "C++ exceptions" in
`walk/walk.h:150-166` (`eh_sites`, `eh_pad`, `eh_action`, `eh_vir`), and `WalkState` embeds a `CodegenEhLsda`.
SUSPECTED for the size of it: I did not read the walker bodies; settle by grepping `walk/` for
`from_ast_builder` and C++-only AST kinds.  C's `cleanup` attribute with `-fexceptions` still needs part of
the EH state.

### [medium] [CONFIRMED] An environment variable changes generated code in about twenty places
`codegen/unit-emit.cpp:780`: `unit.cleanups_disabled = getenv("VCC_NOOPT")`.  It is read for the frame pointer
choice (`arch/x64/vir/function.cpp:447`), shrink-wrapping (`arch/a64/vir/function.cpp:410`), switch tables
(`arch/a64/vir/switch.cpp:20`), load folding and copies (`arch/x64/codegen/print.cpp:59-61`), the record
clean-ups (`lower.cpp:393, 403, 406`), walker folds (`walk/expression.cpp:1719, 6461`, `opt/*.cpp`).  AGENTS.md:
"No environment variable selects an optimization".  Also `VCC_EMIT_STATS` (775, 1154), `VCC_REC_STATS` (779),
`VCC_OBJ_TEXT` (781), `VCC_EMIT_REPEAT` (1239), `VCC_TEST_ALLOCATION_CHECK` (`codegen/vir/build-attempt.cpp`),
read per round.  KNOWN in part: TODO.md R24-65 (one registry for the test aids).  Smallest fix: `-fvir-*`
developer options in `cc::Options`, read once by the driver.

### [medium] [SUSPECTED] arm64's record passes after VIR: which still pay
`arch/a64/codegen/opt.cpp` (`opt_function`, called from `func.cpp:540` at `-O1` and up): liveness, copies,
slots, extensions, dead, fold, flags, and `copies` a second time (`A64RecordPassCopiesFirst/Second`,
2677-2688).  `slots` (664 on) forwards frame-slot values, which VIR's slot promotion and forwarding now do
before allocation, and it is the pass behind the 2026-12-24 miscompile (`doc/CODEGEN-miscompiles.md:89`).
Nothing verifies these passes: `-fvir-verify` and `-fvir-check` end before them.  `doc/OPTIMIZATION.md:99`
lists them as live.  Settle with `VCC_REC_STATS=1` (the counter `rp_count` exists for this): a pass that changes
no record on the suites, SQLite and the kernel sample goes.  x86-64's counterpart `dead.cpp` is already KNOWN
as removable (TODO.md R24-55).

### [low] [CONFIRMED] Dead or test-only code (callers checked with `rg -w`)
- `a64_record_condition_set_last` (`arch/a64/codegen/a64-internal.h:148`): no caller.
- `deflabel` (`arch/a64/codegen/label.cpp:8`): called only by `deflabel_loop` (`label.cpp:30`).
- `em_mulconst` (`codegen/opt/mulconst.cpp`): only `test/codegen-units/rec-mulconst.cpp` calls it.  KNOWN:
  TODO.md R24-15.
- `VPRIV` in the header but used in one file only: `em_unused_local`, `em_const_strcmp`, `em_decl_reuse_values`,
  `em_bound_constant`, `a64_lvalue_base_register`.
- SUSPECTED (one grep, cut off): `CodegenContext` fields `reuse_to`/`reuse_from` (read at
  `walk/expression.cpp:5905`, no write found), `finite_back_edge`, `temporaries_in_use` (only reset, at
  `arch/a64/vir/function.cpp:547`), `eh_cleanup_limit` (also in `walk/walk.h:152`).  Settle with `rg -w` per
  field.
- KNOWN: TODO.md R24-55 (`opt/sibling-values.cpp`, `flow/values`, `tail-borrow.cpp`, the sibling part of
  `tail.cpp`, `control.cpp`, `arch/x64/codegen/dead.cpp` and its flow files change no object),
  `doc/PLAN-x86-vir.md` XV6 (delete the stencils, 4,588 generated lines).

Not dead, though the task asked: `arch/a64/codegen/opt.cpp` (see above), `codegen/rec/` (fall-through,
unreachable and copies serve both CPUs: `arch/x64/codegen/lower.cpp:393-402`; slots serve `opt.cpp`), `flow/`
(graph and mask flow serve `x64/codegen/dead.cpp`; values serve `opt/sibling-values.cpp`), `opt/*` (called from
the walker), `arch/a64/codegen/memory-access.cpp`, `branches.cpp`, `label.cpp`, `fp.cpp`, `eh.cpp` (called by
`arch/a64/vir/`).

### [low] [CONFIRMED] x86-64 allocates registers twice for some functions
`arch/x64/vir/function.cpp:645-653`: when the first allocation used the scratch register in an edge move, or
failed, the allocator runs again with r10 withdrawn.  Harm: the most expensive step of the lowering twice.
Smallest fix: decide r10's role before allocating, or let the allocator report the conflict for the one edge.

### [low] [CONFIRMED] Round reuse is arm64 only
`codegen/unit-emit.cpp:267-272`: a later round reuses a function's chunk for every target but x86-64, which
compiles each function again in each of up to eight rounds.  Fix, or state why in the comment.

### [low] [CONFIRMED] Refusals of valid programs left in the lowerings
With no fallback each is a compile error: `arch/a64/vir/switch.cpp:96-97, 111-112` (`switch_lowering`: the
selector in x16/x17 and a wide case range), `arch/a64/vir/function.cpp:648-650` (`large_frame_scratch`: x17 held
across a frame access with a frame over about 4,000 bytes), `:602` (`over_aligned_slot`), `:557` (exceptions
without unwind tables or on Darwin), arm64 `moves.cpp` (`vector_spill_move_scratch_taken`,
`exchange_with_slot`), `arch/x64/vir/function.cpp:516-575` (constant kinds, `popcnt` without POPCNT; too many
call arguments is KNOWN, TODO.md R24-2).  SUSPECTED as reachable from C: a program for each would settle it;
the failure statistics (`-fvir-stats`) show which occur.

### House rules (one line each)
`?:` in `codegen/unit-emit.cpp:476, 705, 816, 1009-1013, 1240`, `arch/a64/codegen/func.cpp:39, 67, 393-398,
423-428, 483-488`, `arch/a64/vir/calling-convention.cpp:374-375`, `arch/x64/vir/calling-convention.cpp:299`,
`codegen/walk/walk.h:296-298`; lambdas in `unit-emit.cpp:339, 357` and `print.cpp:977`; comma operators as
statement separators (`lower.cpp:86-89`, `debug-rows.cpp:52-53`, `unit-emit.cpp:1115`, `func.cpp:767-775`).
No namespace per module and plain enums: KNOWN, TODO.md R24-42.

### Stale AGENTS.md lines
- `arch/a64/` entry: "`codegen/`: ... expressions, statements, calls (AAPCS64 and Apple's), builtins, inline asm":
  the directory has no expression, statement or builtin files now; it has `func.cpp`, `opt.cpp`, `obj.cpp`,
  `print.cpp`, `memory-access.cpp`, `darwin.cpp`, `eh.cpp`, `asm.cpp`, `abi.cpp`.
- `codegen/walk/` entry: "it calls a CPU only through `LO()`": the walker calls `Target::op_*`;
  "`arch/x64/codegen/`: x86-64's lowering (`x64-internal.h`, `lower.cpp`)" is no longer the walker's lowering.
- "`-fno-shrink-wrap` ... arm64": x86-64 has `X64OpPrologue` (shrink-wrapping) too.
- `codegen/` entry omits `gen/`, `opt/`, `flow/`, `chunk-commit.cpp`, `function-output.cpp`.

## OWNERSHIP

### [high] [CONFIRMED] `e->bail_jump` is used after the frame that set it returned
`CodegenContext::bail_jump` is set by whoever runs next and never cleared: `walk/statement.cpp:2645`
(`walk_function_emit_t`), `codegen/vir/build-attempt.cpp:441` and `:503` (`virbuild_optimized_cost`,
`virbuild_prebuilt_function`), `codegen/data-objects.cpp:596`, and each lowering (`a64 function.cpp:566`,
`x64 function.cpp:736`).  `virbuild_function_try` calls the builder (`build-attempt.cpp:536-539`), lets it
return, and then calls the lowering (`:627-630`).  Any `VLONGJMP` between those two points goes to a frame that
is gone:
- `arch/a64/vir/function.cpp:556-557`: `a64_vir_fail(...exceptions_lowering)` ten lines before the lowering's
  own `VSETJMP` (BUGS, second item).
- `walk/statement.cpp:2644`: `Target::op_begin(e, s)` runs before the walker's `VSETJMP` at 2645; a failure in
  it (`codegen/vir/builder.cpp:28`) would jump to the previous function's buffer.  SUSPECTED: settle by reading
  what the builder's begin can fail on.
- after a lowering returns, `bail_jump` points into its frame until the next function sets it; data objects
  set their own (596), anything else that calls `codegen_fatal_report` (`unit-emit.cpp:77-94`) does not.

Smallest fix: one `VSETJMP` in `virbuild_function_try` around build, passes and lowering; the callees set
none.  That also removes `vir_try` being set and cleared in six places.

### [medium] [CONFIRMED] A longjmp failure path with `malloc`ed scratch on the way
`codegen_fatal_report` jumps; whatever a callee `malloc`ed is lost unless the setjmp site knows about it
(`walk/statement.cpp:2646-2647` frees `pa`).  `arch/x64/vir/switch.cpp:38` `malloc`s the label array and a
failing callee leaks it; `arch/x64/codegen/print.cpp:1012` `calloc`s `eh_seen` with four fatal reports later in
the function (969, 1670, 2181, 2193).  Fix: function scratch from the job region, which the round releases.

### [medium] [CONFIRMED] Unchecked allocations beside the one failure path
`codegen/unit-emit.cpp:698-701` (`owned_head`, `owned_next`), `:705-707`, `:850` (`ctx`), `:954` (`iov`), `:968`;
`arch/x64/codegen/lower.cpp:25` (`calloc` of the context, dereferenced on the next line);
`codegen/debug-rows.cpp:45-49` (`realloc`, `strndup`) and `:102` (`realloc`);
`arch/a64/vir/function.cpp:276-279` answers "true" when `malloc` fails.  Rule: one failure path
(`vout_of_memory`).  Fix: the checked allocators of `common/`, or the job region.

### [medium] [CONFIRMED] Hidden parameters in thread-locals
- `a64_frame_shape` (`arch/a64/codegen/func.cpp:20-27`): written by `a64_function_finish`, read by
  `a64_tail_expand`, `a64_frame_save_base/offset` and the item writer.
- `arch/a64/codegen/opt.cpp:64-65` (`rawp`, `retreads`), `:328-340` (`opt_scratch`), `:616`, `:828`,
  `:2411-2413` (inside `flags()`), `:2594-2595` (`rp_buf`); `arch/a64/codegen/obj.cpp:798` (`cum`);
  `arch/a64/vir/function.cpp:33`; `arch/x64/codegen/dead.cpp:16`; `codegen/rec/copies.cpp:16`;
  `codegen/prepass.cpp:146-147`; `codegen/opt/tail-borrow.cpp:480-482`; `codegen/unit-emit.cpp:490-493`
  (`wb, lsym, lser, ser, lab, pend, pt`), `:1105`, `:1128`.
- `arch/x64/codegen/lower.cpp:58`: a `thread_local Record sink` returned to callers that write an unreachable
  record.

Harm: none is released when a vccd worker thread idles, and the pass order is a hidden contract
(`opt_scratch` is filled by liveness and read by later passes).  Fix: a per-function scratch struct in
`CodegenContext`, allocated from the job region.

### [low] [CONFIRMED] Process-wide state that survives unit to unit
`codegen_context_pool` (`unit-emit.cpp:118`), `codegen_commit_pool` (482), `codegen_round_pool` (625),
`mfpool` (1241), `codegen_round_serial` (690; `em_borrow_answer_serial` keys per-thread answers by it).  The
pools are the intended reuse; they have no trim, so a vccd that once compiled a large unit keeps its
high-water mark (MEMORY).

### [low] [CONFIRMED] Reset lists kept by hand
`CodegenContext` is reset field by field at each function in three places: `walk/statement.cpp:2619-2643`,
`arch/a64/vir/function.cpp:539-564`, `arch/x64/codegen/lower.cpp:285-309` (`x64_begin`).  A field added to the
struct and to none of the lists carries the previous function's value.  Fix: a `FunctionState` sub-struct
assigned `= {}`.

### [low] [SUSPECTED] The debug file table is freed only on one branch
`codegen/unit-emit.cpp:897-945` frees `unit.debug_files` inside `if (dbg)`, where `dbg` is `-g` and not Darwin;
`codegen/debug-rows.cpp:49` fills it whenever a row is added.  If rows are added under `-g` on Darwin, each
round leaks the names.  Settle: whether `codegen_debug_row_add` is reached on Darwin.

### [low] [CONFIRMED] Fixed limits
At most 64 worker contexts (`unit-emit.cpp:687, 849`), 64 float and 64 vector constants per x86-64 function
(`x64-internal.h:236-244`), 64 tail sites, 256 cached x86-64 labels in the commit context, 4,096 VLAs and 1,024
temporary slots per function (`walk/walk.h:64, 97`), 2^22 x86-64 records (`lower.cpp:10`).  Each is a refusal
for a large enough function; what happens at the limit was not read for all of them.

## PERF

n = records (or VIR instructions) of one function unless said.

### [medium] [CONFIRMED] Jump-table lookup is linear, three times per table jump
`arch/a64/codegen/func.cpp:219-227` (`a64_jump_table_find`) scans the function's tables; called at 242-246,
251-256 and 267 for each `A64OpJt`.  O(tables^2) per function; a generated parser or interpreter with hundreds
of switches in one function pays.  Fix: the table index in the record's immediate.

### [medium] [CONFIRMED] Each relaxed `tbz` walks every debug row
`arch/a64/codegen/func.cpp:356-361`: O(relaxed branches x rows) under `-g`.  Fix: one cursor, as
`codegen_debug_rows_remap` does.

### [medium] [CONFIRMED] arm64 parameter registers recomputed for every parameter
`arch/a64/vir/calling-convention.cpp:333-343`: each `Param` query of `a64_vir_fixed_registers_get` assigns the
whole signature again (with a `VALLOCA` of it) and takes one element: O(parameters^2) per function, and the
allocator may ask more than once per value.  x86-64 places them once (`x64_vir_parameters_place`,
`calling-convention.cpp:103`).  Fix: the same on arm64.

### [low] [CONFIRMED] Fixpoints and retries in arm64's record passes
`arch/a64/codegen/opt.cpp:476-498`: liveness iterates round-robin to a fixpoint (O(blocks x passes));
`:584-585` and `:1672-1673` extend liveness with loops over a record range per change; `fold` retries a record
up to four times (`:2377`); `copies` runs twice.  `arch/a64/codegen/obj.cpp:810-829`: branch relaxation
recomputes the prefix sums over all patches for every round (only functions over 1 MB).

### [low] [CONFIRMED] Many whole-function scans before lowering
`arch/a64/vir/function.cpp:260, 354, 375, 414, 587, 593, 615, 639` and `arch/x64/vir/function.cpp:417, 441, 462,
494, 512, 521, 529, 536, 828, 870`: eight to ten separate loops over all instructions for one fact each.  A
constant factor; one scan filling a facts record would do (and serve the shared "prepare" of DUPLICATION).

### [low] [SUSPECTED] `vx_target_before_cold` scans all records
`arch/x64/vir/function.cpp:100-127`: looks for a jump to the return label over every record; settle by how
often the driver calls it (`codegen/vir/lowering-driver.cpp:345`): once per function is fine.

### [low] [CONFIRMED] The debug file table is a linear search under a mutex
`codegen/debug-rows.cpp:33-37`: `strlen` + `memcmp` over all files, with the unit's mutex held, whenever the
row's file differs from the thread's last one.  n = files with code (headers with inline functions in C++:
hundreds).  Fix: the interned name's id as the key.

### [low] [CONFIRMED] x86-64 object output switches items per record
`arch/x64/codegen/print.cpp:1157-1180`: each record is either an encodable `Record` item or text that the
assembler parses again; every change opens and closes an item, and each debug row closes one (1143-1147).
`x64_record_object_prepare` (`obj.cpp:11-90`) sends every SSE/AVX form beyond five scalar ones and every
256-bit move to text.  Harm: vector-heavy functions (Stockfish, Highway) are printed and parsed.  Fix: extend
the list by family; the number to watch is the share of text items.  Label symbols go through a 256-entry
direct-mapped cache, then a name lookup in the assembler (`obj.cpp:143-158`): fine below 256 labels per
function, a formatted name and a hash lookup per miss above.

### Generated code, by reading only
- [medium] [SUSPECTED] A switch that is not dense is a linear compare chain on both targets
  (`arch/a64/vir/switch.cpp:80-121`, `arch/x64/vir/switch.cpp:85-119`).  Settle: whether a VIR pass always
  splits a sparse switch into a tree before the lowering, for C (`em_switch_strategy`) and for prebuilt C++.
- [low] [CONFIRMED] x86-64 dense switch: the selector copied to r10, then `mov r11, lo; sub r10, r11`
  (`switch.cpp:52-64`), ranges the same way (93-97); `lea`/`sub $imm` would do for a 32-bit `lo`.
- [low] [CONFIRMED] arm64 saves d8-d15 through x16 as `fmov` + `str` pairs
  (`arch/a64/vir/returns-and-jumps.cpp:16-35`) where `stp d8, d9` is one instruction.
- [low] [CONFIRMED] arm64 exchanges two registers with three `eor`s (`arch/a64/vir/moves.cpp:227-341`, the
  exchange case); x86-64 goes through a temporary.
- KNOWN: TODO.md R24-71 (no FMA but in C on arm64), R24-72 (a `double` across a call in a slot when unwind
  tables are on), R24-74 (shrink-wrapping when one path has the call).

## MEMORY

### Record sizes
| Record | Bytes | Where |
|---|---|---|
| `A64Record` | 16 | `arch/a64/codegen/instruction.h:157-170` |
| `Record` (x86-64) | 16 (static_assert) | `codegen/rec/record.h` |
| `CodegenDebugRow` | 24 (6 x u32) | `codegen/codegen-internal.h` |
| `CodegenChunk` | 40 | `codegen/codegen-internal.h` |
| `CodegenDataRelocation` | about 40 | `codegen/codegen-internal.h` |
| `CodegenEhLsda` | about 11 KiB, embedded in every `CodegenContext` and in `WalkState`, `memset` per function | `arch/a64/vir/function.cpp:552` |
| `X64LoweringContext` | about 5.5 KiB (64 vector constants of 68 bytes, 64 float constants) | `x64-internal.h:226-290` |
| `WalkState` | about 190 KiB (two arrays of 1,024 temporary slots, 1,024 local slots, 4,096 VLAs, the LSDA) | `walk/walk.h:107-250` |
| `A64VirContext` | about 14.6 KiB on the stack (`operand_values[512]`, `operand_registers[512]`, `edge_branches[1024]`) | `arch/a64/vir/lowering-internal.h` |
| walker argument buffer | 256 `WalkArgument`s on the stack | `walk/statement.cpp:2616` |

### [high] [CONFIRMED] Address space reserved per thread for object output: about 72 GiB, never released
`codegen/unit-emit.cpp:511-526`: on a thread's first commit, three 4 GiB and three 16 GiB reservations
(`wb`, `lsym`, `lser`; `lab`, `pend`, `pt`) = 60 GiB, kept for the thread's life; `:1105-1134` two more 4 GiB
text buffers (`all`, `mo`); `arch/a64/codegen/obj.cpp:798-803` another 4 GiB (`cum`); and `:502-504` a 4 GiB
`emit.loff` job region per commit (released to the pool).  They are mapped where touched, so resident memory is
small, but the rule is "reservations at most clang's", `ulimit -v` and the vccd process count them, and each is
sized for the worst function (2^32 words, 2^30 labels of 16 bytes).  Smallest fix: size them from the unit (the
largest function's record and label counts are known when the commit starts) and take them from the commit's
job region.

### [high] [CONFIRMED] About 6 GiB reserved per worker context, up to 64 contexts
`codegen/unit-emit.cpp:120-185` per `CodegenContext`: records 256 MiB (2^24 x 16), raw text 256 MiB, output
4 GiB, data 256 MiB, relocations 64 MiB, label reference counts 16 MiB and states 4 MiB, cases 16 MiB, the
round log 1 GiB (2^28 x 4), slot allocations 20 MiB (2^20 x 20), EH sites 24 MiB (2^21 x 12) plus nodes.
x86-64 adds 2 x 192 MiB (`arch/x64/codegen/lower.cpp:10-31`: 3 x 2^22 records, twice) and does not use the
arm64 record buffer.  The contexts are pooled across units (`codegen_context_pool`).  Smallest fix: the
target's buffers only; output and log sized from the unit's function count.

### [medium] [CONFIRMED] arm64's pass scratch grows to the largest function and stays
`arch/a64/codegen/opt.cpp:342-388`: thirteen arrays of twice the largest function's record count (about 170
bytes per record), `malloc`ed per thread, never shrunk or freed; the same for the slot scratch (616, 828),
`flags()`'s arrays (2411-2413) and `rp_buf` (2594).  One 1,000,000-record function leaves about 170 MB per
worker thread in a vccd.  Fix: the function's job region.

### [low] [CONFIRMED] Two allocation schemes in one function
`codegen_unit_round_emit` (`unit-emit.cpp:670-1215`) takes job regions and also `calloc`s per-symbol arrays per
round (`owned_head`, `owned_next`, `function_flags`, `debug_frames`, `debug_inline_trees`); `CodegenKeep`
copies every function's chunk and log for the next round (575-622) into its own mappings.  Up to eight rounds
repeat it.

What is released: x86-64's record buffers are unmapped when the worker finishes (`lower.cpp:36-49`,
`x64_context_free`); job regions go back to their pools; `CodegenKeep` is unmapped (`unit-emit.cpp:560-572`).
Everything listed as thread-local above is not.

## BUGS

Found by reading; no program was run.

1. [high] [CONFIRMED by reading] **arm64: the duplicated epilogues do not restore q8-q15.**
   `arch/a64/codegen/func.cpp:386-499` (`a64_tail_expand`) builds the epilogue placed at a `return`
   (`A64OpTail`, condition 4, when `dup`) and before a sibling call (conditions 2, 3) from the x-register pairs
   only (455-466), then the frame (467-479).  The vector pairs the prologue saved
   (`a64_frame_shape.vector_save_bytes`, set at 603-608 for `preserve_all` and for a function whose inline asm
   clobbers d8-d15, `e->saves_d8_d15`) are restored only by the shared epilogue at the end (text 888-891, items
   128-130).  `dup` (391-398) counts `ncs` alone, so a function with an asm that clobbers d8 and with an early
   `return`, or with a sibling call, leaves d8-d15 as the asm wrote them: the caller's callee-saved registers
   are corrupted.  Smallest fix: when `vector_save_bytes != 0`, `dup = false` and no sibling-call expansion
   (jump to the shared epilogue); or add the `ldp q` pairs to `seq` (the buffer is `std::array<A64Record, 20>`
   and `add` at 389 must count them).  A test: a function with `asm("" ::: "d8")` and two returns, d8 checked in
   the caller.

2. [high] [CONFIRMED by reading] **arm64: a failure reported before the lowering's `setjmp` jumps into a
   returned frame.**  `arch/a64/vir/function.cpp:556-557` calls `a64_vir_fail` (`moves.cpp:11-16`,
   `VLONGJMP(e->bail_jump, 3)`) for a function with exception handling when unwind tables are off or the target
   is Darwin; the lowering's own `VSETJMP` is at 566.  The buffer was last set by the walker
   (`walk/statement.cpp:2645`) or by `virbuild_prebuilt_function` (`codegen/vir/build-attempt.cpp:503`), both of
   which returned before `virbuild_function_try` called the lowering (`:627-630`).  Undefined behaviour instead
   of the "exceptions_lowering" error: for example C++ with a `try` compiled with
   `-fno-asynchronous-unwind-tables`, or for arm64 Darwin.  Smallest fix: move the test below line 574, or
   `*why = ...; return false` as the allocation failure at 428-433 does.  See OWNERSHIP for the general fix.

3. [medium] [SUSPECTED] `walk/statement.cpp:2644`: `Target::op_begin` before the walker's `VSETJMP` (2645), the
   same hazard if the builder's begin can fail.

4. [medium] [SUSPECTED] Valid C refused by a lowering (ARCHITECTURE, "Refusals"): `switch_lowering` and
   `large_frame_scratch` on arm64 depend on which register the allocator chose, so a small source change makes
   them appear.

5. [low] [CONFIRMED] Unchecked `realloc`/`strndup`/`calloc` results dereferenced (OWNERSHIP).

6. [low] [SUSPECTED] `arch/a64/vir/switch.cpp:20` against `arch/x64/vir/switch.cpp`: `VCC_NOOPT` changes
   arm64's switch form and not x86-64's; harmless, but the two are compared by the same harnesses.

KNOWN: `doc/CODEGEN-miscompiles.md` 2026-12-24 (a store before `asm goto` dropped by arm64's `slots` pass;
fixed); TODO.md R24-82 (`sdiv` of the minimum by -1 traps on x86-64), R24-2, R24-107.
