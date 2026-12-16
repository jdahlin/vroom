# Plan: remove the pre-IR (steps PI0-PI4)

Status (2026-12-16): PI1-PI3 done, and of PI4 `va_arg`; the findings are
under each step.  The text before them is the proposal as written from
reading origin/main (c32ad691e), nothing built or measured then.  Not run:
the Linux kernel, PostgreSQL, run-time speed.

## Recommendation

Keep the C walker.  Replace what is under it: the walker's target operations
(`codegen/vir/lower-*.cpp`) write VIR's builder form directly, locals are
slots that `promote` turns into SSA (as C++ does), and the few values that
cross a join become slots.  Then SSA construction, the pre-IR and `to-vir`
go.  There is one path at every step, no fallback and no period of
duplicated code.

This does not wait for CV8, and CV8 is no longer what it was: C++ is already
always built as VIR, and a C++ function reaching the walker is an error
(`codegen/vir/build-attempt.cpp:266-280`).  The pre-IR's only client is C.

It does not remove the walker (10.8k lines) or the bulk of `lower-*`
(10.9k).  It removes about 3k lines and lets C call `codegen::gen`'s builders,
which is what the paused builtin sharing needs.

## 1. What the pre-IR is today (confirmed)

C: AST -> walker (`codegen/walk/`, templated over `VirbuildWalkTarget`,
`walk/target.h`, about 100 operations) -> `lower-*` -> pre-IR -> `to-vir` ->
`canon` -> the pass table on VIR -> arm64 or x86-64 lowering.

C++: `frontend/cplusplus/vir-build/function.cpp` (17k) ->
`gen::FunctionBuilder` -> `PrebuiltFunctions` -> the pass table from `canon`
(`build-attempt.cpp:285-420`).  The rows before `canon` are skipped.

The pre-IR proper:

| File | Lines | Job |
|---|---|---|
| `vir/preir.h` | 652 | pre-IR structs; also the state the back ends keep, and the asm descriptor encoding |
| `vir/preir.cpp` | 179 | append instruction, constant, block; `virbuild_fail`, scratch |
| `vir/ssa-construction.cpp` | 202 | Braun et al.'s reads and writes of "variables" |
| `vir/ssa-dominators.cpp` | 450 | the same for large functions, by dominance frontiers |
| `vir/block-parameters.cpp` | 209 | trivial and dead block parameters |
| `vir/cfg.cpp` | 335 | jump threading, reverse postorder, predecessors |
| `vir/to-vir.cpp` | 595 | pre-IR to VIR; `-g` value records (lines 205-430) |
| `vir/preir-check.cpp` | 550 | `-fvir-passes=verify` before VIR |
| `vir/pipeline.cpp` | 208 | sealing, the pass runner, emission order |
| `vir/shift-counts.cpp` | 40 | |

About 3.4k lines.  Six pass-table rows run on it: `thread`, `rpo`, `preds`,
`seal`, `trivial`, `to-vir` (`pass-table.cpp:167-215`).  No optimization is
left on it except jump threading and trivial parameters
(PLAN-vir-passes.md moved the rest).

Variables SSA construction handles (`preir.h:218-234`):

- walker register names 0-254 (a stack of temporaries, `lower-value.cpp:94-129`);
- result pieces, exception, selector, computed-goto address
  (`lower-call.cpp:2027,2106,2126`, `lower-control.cpp:735-935`,
  `exceptions.cpp:162-350`);
- eligible C locals, at `-O1` and up only (`lower-memory.cpp:1026`,
  `virbuild_local`; read and written at `364`, `479`, `1154`).

So the whole use of SSA construction is about two dozen call sites.

Other users of pre-IR state:

- **Inline asm**: descriptors are built in `extra[]` and joined by `to-vir`
  (`preir.h`, "An asm statement's operands"); `arch/*/vir/inline-assembly.cpp`
  read the encoding through `preir.h`.  `asm goto` writes into its label
  blocks (`lower-asm.cpp:651-676`).
- **Calls**: classification is `virbuild_classify` (`lower-call.cpp:117`),
  x86-64 and Win64 via `arch/x64/codegen/abi*.cpp`.  This duplicates
  `gen::classify`, which C++ uses.
- **Debug info**: `-g -O2` value records are positioned in pre-IR terms
  (block, after instruction): `debug_value_note`, from `lower-memory.cpp:480,
  1157` and `ssa-construction.cpp:129`, placed by `to-vir.cpp:205-430`.
- **Exceptions**: `exceptions.cpp` builds C's pads from the walker's cleanup
  nodes.
- **Slots**: `virbuild_slot` owns frame-offset ranges
  (`lower-memory.cpp:207`); `virbuild_slots_place` (`lower-memory.cpp:105`) is
  used by both back ends, so it stays.
- **Inlining**: C inlines in the walker (`walk/statement.cpp:2104`), C++ on
  VIR (`vir/inline.cpp`).  Neither depends on the pre-IR's structure.
- **Back ends**: `arch/a64/vir` and `arch/x64/vir` include `preir.h`
  (`lowering-internal.h`) for `VirbuildContext`, not for pre-IR instructions.

## 2. What `codegen::gen` lacks for a C client (confirmed in `gen.h`)

- A way to attach to a function already being built: the constructor starts
  one from a `Signature`.
- Alias classes: `Place` has none; C's loads and stores carry one
  (`to-vir.cpp:180`).
- Atomics: sequentially consistent, 4 or 8 bytes only.
- `classify` refuses misaligned or overlapping fields, some vectors, Win64.
- No wide `_BitInt`, `__int128` or `_Complex` operations, general vector
  operations and shuffles, `setjmp`/`longjmp`, prefetch.
- No cleanup stack and no builtin table.  C++ has its own atomics, builtins,
  `__int128` and vector code in `vir-build/function.cpp`, private to
  `SemanticNode`; C has its in `lower-*`.

The last point is where the lines are: two implementations of one feature,
one per front end.  `gen` is the place for one.

## 3. Routes considered

| Route | New code before the first deletion | Peak extra lines | Verdict |
|---|---|---|---|
| A. A second C-to-VIR path, per function, walker as fallback | the C AST's whole semantics | +10k to +18k (inferred from `vir-build`'s 17k) | no |
| B. A second walker target on `gen`, per function fallback | about 100 operations, plus name to value | +6k to +10k (inferred) | no |
| C. CV9 as written: rewrite the walker on `gen` | as A or B | as A | not as one step |
| D. Change the existing target operations in place | a few hundred | about 0 | **recommended** |

A and B also need a selector option, a CI mode that forbids silent fallback,
and every C fix made twice until the flip.  C++ did that and it took a second
implementation of 17k lines; C has no new semantic tree that would pay for it.

## 4. Steps

Line figures are estimates of the net change, not measurements.  Each PR in a
step must itself be net negative or neutral, except where noted.

### PI0 Measure the joins (no merge, 0 lines)
On a scratch branch: count, by walker construct, the placeholder parameters
that survive `trivial` for variables below `VIRBUILD_LOCAL_VARIABLE_FIRST`,
over the C suites, SQLite and the kernel.  Also list every append to a block
other than the current one (`lower-value.cpp:37`, `lower-asm.cpp:651-676`).
Expected (inferred): `?:`, `&&`, `||`, `switch` results, statement
expressions, inlined returns.  **Stop here** if names cross joins in ways
that cannot be put in a slot at a handful of walker sites.

Done 2026-12-16 (instrumented build, not merged): x86-64 `-O2` over
`src/test/{vcc,gcc-torture,tcc-tests2}` and SQLite: 2789 joins that survive
trivial-parameter removal, all of names 0-5 (1730) and the result variable
(1055, plus 4 others).  Writers: values loaded or computed on two arms
(`walk_lvalue_load_t`, `walk_value_convert_t`, `virbuild_bin`, `_fcmp`, `_cmp`),
`virbuild_ret`'s shared result, `va_arg` on SysV, atomic loops and
read-modify-write, switch values, inlined returns.  All are walker or
target-operation sites with explicit branches, so each can write a slot: go.
Not measured: arm64, the kernel.

### PI1 C locals are slots at every level (-150 to -350)
`virbuild_local` returns false always; delete it, `variable_types`,
`variable_is_signed`, the local variable limit and its retry
(`build-attempt.cpp`, `virbuild_function_compile`), and the walker-side
`-g` value records if `promote`'s cover them.
Extra gate: `-O2` `.text` size and instructions on SQLite and zlib;
`debug-coverage`; compile instructions (budget +1%).  `promote` has its own
limits (inferred; check `VIR_MAX_BPARAM` on the kernel's largest functions).

Done 2026-12-16, in a narrower form than written above: `virbuild_local`
stays (it holds the local's VIR type), and a local's read and write are a
typed slot load and store that `promote` turns back into values.  Simply
returning false from it cost 7.6% of SQLite's `.text` at `-O2`: the walker's
loads and stores carry no C type, so pointers became integers and `int`s were
sign-extended early.  As done: SQLite `.text` +0.2%, the suites' files +0.04%
together; `-g -O2` records come from `promote` (the local is a slot local to
the debug machinery), `debug_value_note` is gone.  -33 lines.  The C suites
pass at -O1..-O3 (x86-64) and -O2 (arm64, qemu) and `ctest` 243/244
(`packages.stockfish.bench`, a C++ build).  Not run: kernel, PostgreSQL,
run-time speed.

### PI2 Delete SSA construction (-900 to -1,100)
Names become a flat `name -> value` array (a name is written once per path;
dominance makes the value usable in later blocks).  Joins found by PI0 write
a slot that `promote` removes.  Delete `ssa-construction.cpp`,
`ssa-dominators.cpp`, `block-parameters.cpp`, the variable table, the `seal`
and `trivial` rows and `-fvir-ssa-dominators`.
`-O0` has no `promote`: a join is then a store and a load, as clang's.

Done 2026-12-16.  Not by changing each join site: `variables.cpp` turns
any read in another block than the writer's into a load of a slot of its own
and stores into it from the nearest writing predecessors after the walk (row
`joins`).  SSA construction, sealing, the dominator path, both block-parameter
passes, the value forwarding array, critical edge splitting and
`-fvir-ssa-dominators` are gone.  Costs, both against PI1: SQLite `.text` at
`-O0` +1.6% (join values go through memory there); the files of the suites
plus SQLite at `-O2` are 0.7% smaller.  Against main, SQLite `-O2` compiles
with 2.1% more instructions (PI1 and PI2 together; expected to come back with
PI3, not measured).

### PI3 Write VIR directly (done, -726)
`virbuild_insn_append` and friends call `vir::insn_add`; labels map to blocks
at the end, as `FunctionBuilder::finish` does (share that code).  SPEC-vir
2.6 allows blocks in any order and unreachable ones; a block's instructions
must be appended while it is the last one.  Delete `to-vir.cpp`, `cfg.cpp`,
`preir-check.cpp`, `preir.cpp`, the pre-IR structs and the six rows; what
remains of `preir.h` is the back ends' state and the asm encoding (rename).
Jump threading, if it matters, is a VIR pass or already `join-blocks`.
The `lower-*` code that reads earlier instructions (`V->insns[..]`, 23 sites
and more through helpers) reads `vir::Insn` instead.
The largest step; split by slots, `-g`, asm, exceptions only if each half
builds alone.

Done (2026-12-16).  The walker appends VIR itself (`builder.cpp`): a walker
block is a VIR block from the start, and at the end of the walk
(`pipeline.cpp`) jumps to empty blocks are threaded, the join stores are
inserted (`vir::Editor`), and the `canon` row puts the blocks in reverse
postorder (`vir::canon`'s new argument, which visits successors in the order
the old `rpo` row did).  `to-vir.cpp` is what is left of it,
`debug-values.cpp`; `cfg.cpp`, the pre-IR structs, the pass table's facts
(needs, makes, keeps) and the rows `thread`, `rpo`, `preds`, `joins` and
`to-vir` are gone.

PI3 removed 726 lines of `src/` without tests (the plan said 1,500 to 1,900:
the debug-value code and the threading stay).  Against PI2, on SQLite:
`.text` identical at `-O2`, +64 bytes at `-O0`, +0.8% at `-O1`; compile
instructions -1.5% at `-O0`, +0.5% at `-O2`.  ctest (but
`packages.stockfish.bench`, which failed before PI1), the C suites at
`-O1` to `-O3` with `-fvir-verify -fvir-check` and at `-O2` on arm64 under
qemu pass.  Not run: the kernel, PostgreSQL, run-time speed.

### PI4 One implementation per feature in `gen` (negative per PR)
With C writing VIR directly, a walker operation can wrap the current function
in a `FunctionBuilder` (add an attaching constructor and `Place`'s alias
class) and hand it values.  Move one feature at a time, deleting C's `lower-*`
code and C++'s private copy in the same PR: builtins first (the paused
study), then classification (`gen::classify` for `virbuild_classify` and
`x64w_classify`), atomics, va_arg, aggregates.  No total is claimed until the
first two are done.

Status (2026-12-16): va_arg done, out of order (the simple builtins turned out
to have no duplicate worth removing: one instruction each).  The walker makes
a `gen::Passing` from its own classification and calls
`FunctionBuilder::next_argument` in a block of its own (the attaching
constructor, `finish_fragment`); C's AAPCS64 and System V copies are gone
(-230 lines in src without tests).

Classification: tried for AAPCS64 records, not taken.  `gen::classify` takes
a flat list of fields, so C needs a walk of its types that is about as long
as the one it replaces (`a64_abi_hfa_scan`; `x64_abi_classes_find` stays for
result registers and wide records).  Estimated, not built in full: about -50
lines for AArch64 and about none for System V, against ABI risk.  It pays
only if C's types are ever flattened for another reason.

CV9's full rewrite of the walker is then a separate, optional decision; this
plan does not need it.

PI1-PI3 total: about -2,500 to -3,300.

## 5. Gates

Every step:

- `vtest suite vcc|gcc|tcc|inline|alias|abi|eh|bitint|atomic -O 0..3` with
  `--vflags '-fvir-verify -fvir-check'`, x86-64 and arm64 (`VTEST_QEMU=1`).
- `vtest suite vir`, `asm-shape`, `asm-random`, `dwarf`; `ctest --preset vcc`
  (includes the C++ suites: the back ends and pass table are shared).
- Kernel: `bench/kbuild.py`, then `bench/boot-test.py`.
- `ctest --preset vcc -L packages` (zlib, sqlite3).
- PostgreSQL build and `meson test`, and zlib run-time parity with clang
  `-O2`: **no harness for either is in origin/main** (`bench/pg`, `bench/zlib`
  and `bench/vcc-same.py` are gone).  Run them by hand with a recorded recipe,
  or restore them before PI1.
- Object comparison with the base build.  Byte identity is not expected:
  block order and value numbering change.  Compare `.text` size per function
  and triage the differences.

## 6. Risks

- **Code quality at -O2** (inferred): `promote` must do what eager SSA did
  for locals, including across `setjmp` (`virbuild_local` excludes it today)
  and volatile.  PI1 isolates this.
- **-O0** (inferred): join slots add stores and loads.
- **`promote`'s cost** on huge functions; `ssa-dominators.cpp` exists because
  Braun's walk was blocks x variables.  `promote` has not been checked
  against the same inputs here.
- **A name read where its write does not dominate**: silent wrong value
  today becomes a verifier failure; run PI2 and PI3 with `-fvir-verify`.
- **Block order** changes code layout and `-g` line rows.
- **Forwarding and slot bookkeeping** (`slot_plus_one`, dead-slot scan) may
  rely on editing pre-IR; some stores may need another VIR pass (inferred).
- **Other sessions** edit `lower-*` often (187 commits touching walk, vir and
  gen since 2026-12-08); PI3 needs a quiet window.

## Not confirmed

No build was run.  Not read: most of `lower-*`, `walk/expression.cpp`,
`to-vir.cpp` past its start, `slot-promotion.cpp`.  The split between code the
C++ path reaches and code only C reaches came from a name-matching script,
good for orientation only: apart from the pass table and lowering driver, the
C++ path reaches a few hundred lines of `codegen/vir/` (slot placement,
`virbuild_finish`, asm register helpers).
