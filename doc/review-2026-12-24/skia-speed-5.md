# Track SKIA-SPEED-5: PR #1621 (origin/vir/skia-speed-5, tip 51f98d23f3) and PR #1619

Read-only review. File:line refer to the branch tip (`git show origin/vir/skia-speed-5:PATH`) unless
"main" is said. Nothing was built or run. #1619 (ce89f5fd61 + 4832cf8d7c) is already merged on
origin/main (1a884b98a4); the review worktree c08a8e4ac0 is one merge older.

## Findings

### CORRECTNESS

**S5-C1 (high) thread-branches retargets a predecessor's terminator as if it were always `br`/`brif`**
- Commit 9f9d3715f8 (still so after 0690abcb58, 9ceec703f3). `src/vir/pass/thread-branches.cpp:284-313`
  (`copy_make`), `:125-156` (`way_known`), `:255-281` (`thread_find`).
- `way_known` gives a way `Known::True/False` from the dominator walk (`:150-155`) whatever the
  predecessor's own terminator is: a predecessor p that ends in `switch` and whose only way in is a side
  of `brif c` is "known". `thread_find` never looks at the predecessors' terminator kinds. `copy_make`
  then does `if (from.op == Br) from.a = block; else if (from.b == way.block) from.b = block; else
  from.c = block;` (`:306-311`). For a `switch` (SPEC-vir 82: `b` = default block, `extra[c]` = cases)
  this (a) overwrites `c`, the index of the case list, with a block number when m is reached by a case,
  and (b) when the default goes to m and a case does too, moves only the default: the case edge still
  enters m, which in the all-decided shape is now `br other`, i.e. the wrong side with no verifier error.
- Reachable: `virbuild_empty_blocks_thread` (main `src/codegen/vir/pipeline.cpp:12-52`) forwards switch
  targets through empty `br` blocks, so `if (c) { switch (x) { case 1: f(); break; case 2: break; } }
  if (c) g();` gives a switch behind `brif c` with a case edge straight to the second `brif c`.
  (Invoke/asmgoto are excluded there, `ibr` targets carry VirBlockFlagAddr, so switch is the case.)
- Harm: corrupt VIR (verifier error only with -fvir-verify) or a silently wrong branch at -O1 and up.
- Smallest fix: in `thread_find`, a way whose terminator is not `Br`/`Brif` is `Known::No` and blocks the
  copy (what vectorize.cpp's `terminator_redirect` does, main `src/vir/pass/vectorize.cpp:3667`); better,
  one shared "replace successor old by new" on the target iterator (`vir.cpp:485-556`).
- Confidence: CONFIRMED by reading; no fixture covers a non-branch way in (a `keep-never-switch-way-in.vir`
  would settle it).

**S5-C2 (medium, SUSPECTED) a "dying" reload is trusted across the branches of its own instruction's lowering**
- Commits 592d636a38, c20ee67b5a. `src/vir/dying-reloads.cpp:104-150`, `src/arch/x64/codegen/copies.cpp:190-223`
  (`load_operand_dead_after`: with `dies`, a branch/label/call ends the scan with "dead").
- The mark is per VIR instruction ("only instruction pos reads the register"), the fold is per record.
  A VIR instruction that x86-64 lowers to several records with a branch or label between two reads of
  one operand register gets the first read from the slot and the later ones from a register never
  loaded. c20ee67b5a fixed exactly that for `switch` and for five casts by naming those opcodes in
  `dying-reloads.cpp`; nothing derives the list from the lowering. Candidates to check by reading
  `arch/x64/vir/instructions.cpp`: `U2f`/`F2u` (`:2630-2680`), the atomics and `rep` expansions, wide
  shifts, `select` runs (`:545-628`, safe today only because their readers are not foldable opcodes).
- What would settle it: a table in the x86-64 lowering, "this opcode reads operand k in more than one
  record", asserted in the record emitter, or the fold refusing to pass a branch that belongs to the
  reader's own VIR instruction.

**S5-C3 (low) duplicate row in programs.tsv at the PR tip**
- Merge 51f98d23f3. `src/test/cxx/sema2/programs.tsv:3685` and `:3687`: `vector-select-by-sign-bit`
  twice (4832cf8d7c put it after `vector-select`, cf221aa439 before). Whether `expectation_load` minds a
  repeated key is not checked here; the next `--bless` rewrites it. Fix: delete one line.

### DUPLICATION

**S5-D1 (medium) "a branch above decides this condition": three implementations, the new one the weakest**
- 9f9d3715f8, fdee121241.
  1. simplify: `DominatingBranches` + `dominating_comparison` + `dominating_same_comparison`
     (`src/vir/pass/simplify/rules.cpp:733-870`), walk of 16 dominators entered from a single
     predecessor's brif, with ranges, inverted and exchanged conditions. Users: `icmp_simplify`,
     `repeated_branches_fold` (`simplify.cpp:915-935`) and, new, `decided_compares_fold`
     (`value-numbering.cpp:825-852`).
  2. thread-branches: `condition_of` / `side_known` / `way_known`
     (`thread-branches.cpp:88-156`), the same walk (64 dominators) for the same value or its `== 0`,
     `!= 0` only. Its own fixtures `keep-todo-less-than-implied.vir` and `keep-todo-opposite-compare.vir`
     are what (1) already answers.
  3. condition-merge (main `condition-merge.cpp:380-540`): a predecessor that passes a constant to a
     block that only tests its parameter jumps on directly: thread-branches' "c is a parameter of m,
     what the way passes may be a constant" case (`:129-142`) for a block without other instructions.
  (null-checks is a different source of facts, access not branch; fine as it is.)
- Also inside simplify: for a brif on a compare, `decided_compares_fold(state, b, t)` (new, `:873-875`)
  and `repeated_branches_fold` now ask the same `dominating_comparison(b, cond, 1, 0)`.
- Harm: three places to fix for one rule; thread-branches threads fewer branches than the simplifier
  can decide; 16 vs 64 bounds drift.
- Smallest fix: move `DominatingBranches`/"what does edge p->m say of condition c" out of
  `vir::simplify` (it needs only `resolve`) into a header next to `alias.h`, with an entry "decided on
  this edge"; thread-branches and condition-merge's constant case call it.

**S5-D2 (medium) "the readers of a duplicated block's values" (SSA repair) is written per pass**
- 9f9d3715f8 extracted the copy map (`pass/block-copy.h`) from rotate-loops, but the other half is still
  private to each: thread-branches `readers_find`/`meeting_find`/`readers_rename`
  (`thread-branches.cpp:186-252, 317-352`), rotate-loops `readers_find`, unroll's `exit_value`,
  unroll-branches `loop_contents`. Each scans "every block that X dominates" with
  `for (b = 0..block_count) if (!block_dominates(f, x, b)) continue;`.
- c765f7d2f8 is the evidence: the same fix (filter by the header's dominance) pasted into two passes,
  one through `ind_dominates` (`induction-offsets.cpp:100`, a private copy of `vir::block_dominates`,
  also in pointer-inductions on main) and one through `vir::block_dominates`. Blocks carry
  `preorder`/`preorder_last`; an iterator over a dominator subtree (blocks by preorder) would make all
  of them O(subtree) instead of O(blocks) and remove the copies.
- Smallest fix: `vir::dominated_blocks(f, b)` range (preorder index built with the dominators) and a
  shared "uses of block m's values outside m" visitor in block-copy.h.

**S5-D3 (medium) two "dies at its reader" analyses with separate exception lists**
- 592d636a38. `x64::vir_value_dies_at_reader` (`src/arch/x64/vir/folds.cpp:1179-1215`, for VIR loads) and
  `vir::dying_reloads_mark` (`src/vir/dying-reloads.cpp`, for reloads). The first already knew "a switch
  compares its selector once per case" and the block-argument rule; the second was written without
  them and miscompiled a spilled switch until c20ee67b5a copied the rule (`dying-reloads.cpp:138`). They
  will diverge again with the next multi-record lowering (S5-C2).
- Fix: one predicate "instruction i reads operand k exactly once, in one record" owned by the x86-64
  lowering, asked by both.

**S5-D4 (low) a third private "redirect this successor"**
- `copy_make` (`thread-branches.cpp:299-312`) beside vectorize's `terminator_redirect` and
  condition-merge's redirect table; none handles every terminator kind (see S5-C1).

**S5-D5 (low) bounds of a value: `value_below` grown instead of known-bits**
- 970b343b0b adds the `Load` case to simplify's private `value_below` (`rules.cpp:1309-1355`) for "a small
  number shifted out is 0"; `vir/known-bits.cpp` (z(v): v < 2^z), `vir/facts.cpp`
  `value_possible_bits`/`value_leading_zero_bits` and `codegen/known-bits.cpp` answer the same
  question. KNOWN in spirit (PLAN-quality), but this commit adds to the fourth copy.

**S5-D6 (low) who decides nsw under -fwrapv: the caller and the builder**
- 33fde25d1c. `FunctionBuilder::signed_wraps` (`codegen/gen/function-builder.cpp:1161`) overrides the
  `no_signed_wrap` argument, while the old C++ lowering computes `nsw = is_signed && !r.wrapv` at the
  call (`frontend/cplusplus/vir-build/conversions.cpp:419`) and the C walker at
  `codegen/vir/lower-value.cpp:390`. Rust's four `FunctionBuilder` constructions pass nothing. One owner
  (the builder, constructed from the options) would let the callers drop theirs.

### ARCHITECTURE

**S5-A1 (high) the allocator asks which target it is**
- 746204a3ca. `src/vir/register-allocation.cpp:1650-1661` `alloc_scratch_may_hold`:
  `if (a->function->target == vir::Target::X8664linux) return true;` else "no slot move or constant on
  this edge", because arm64's lowering uses its second scratch (x17) to address slots of a large
  frame. First target test in the allocator (the file had none on main); the synthetic target of
  viralloc silently gets arm64's rule. c07013287d broke arm64 (gcc/pr28982b) for the hours between.
- The allocator's contract so far: the target answers through `TargetRegisters`/`AllocOptions`. Fix: a
  field there ("the scratch may hold a value over an edge's slot moves"), set by x86-64.
- CONFIRMED by reading.

**S5-A2 (high) dying-reloads: x86-64 lowering knowledge in src/vir, and outside the checker**
- 592d636a38, c20ee67b5a. `src/vir/dying-reloads.cpp:104-108` lists the opcodes that "may be lowered to
  nothing" (Trunc, Ext, Bitcast, P2i, I2p) and `:138` that a switch reads its selector many times: both
  are facts of `arch/x64/vir`, not of VIR. Only x86-64 calls it (`arch/x64/vir/function.cpp:657`) and
  viralloc, to print `, dies`.
- The allocation checker (`register-allocation-check.cpp`, untouched by the PR) models a reload as
  "register := slot" whether `dies` is set or not, so -fvir-check and the viralloc sweeps prove nothing
  about the new mark; both faults of c20ee67b5a passed it. (The other allocator changes, c72e117230's
  hoisted stores and c07013287d's cycles, are ordinary `VirEditStore`/moves and are checked as before:
  good.)
- Fix: move the file to `arch/x64/vir/` or pass the two facts in as a callback; teach the checker that
  after a dying reload's instruction the register holds nothing.

**S5-A3 (high) "which paths have a frame" has three owners and a printer that guesses**
- 145250011f, e775868524, ce89f5fd61, c20ee67b5a. The save point is chosen in the allocator before
  placement (`alloc_save_point_find`) and now again after it (`alloc_save_point_spills`,
  `register-allocation.cpp:3281-3341, 4149-4153`, with 0 and VIR_BLOCK_NONE as two sentinels,
  `:4059-4061`); the lowering places `X64OpPrologue`, the early epilogue and the jump round it
  (`arch/x64/vir/function.cpp:17-21, 100-125`); the printer then re-derives whether anything in front
  uses the frame (`arch/x64/codegen/print.cpp:888-925` `x64_frame_is_made_later`: record effects, and for
  raw text a search for "%rbx", "%r12", ...) and silently makes the frame at the entry if so.
- Four of this PR's fixes are symptoms: a branch falling into the early epilogue (ce89f5fd61), CFI
  after an early epilogue (c20ee67b5a), a tail call reading its target from the frame it left
  (c20ee67b5a; e775868524 introduced the fold, `copies.cpp:232-287`, with its own rule
  `address & ~X64_TEMPORARIES`), and the tail call's register against the canary's r11
  (`instructions.cpp:2057-2063`). Each is a local patch at the place that tripped.
- Harm: no single place states "before S: no slot, no callee-saved register, no CFA change; after the
  epilogue: no frame read"; the printer's fallback hides an allocator mistake as slower code.
- Fix: one record-level check after lowering (debug and -fvir-check builds) that walks the records by
  region and fails instead of falling back; the printer then trusts it. (`shrink_spills` is on for
  x86-64 alone because only its printer has that fallback: arm64 would need the check first.)

**S5-A4 (medium) x64_vir_copies_bypass: a VIR pass outside the pass table that leaves ill-typed VIR**
- c876226143, ebbeee41d2, 970b343b0b. `src/arch/x64/vir/folds.cpp:900-1003`, called straight from
  `x64_vir_function_lower` (`function.cpp:397`). It rewrites operands past vector casts, `vextract 0`
  and `trunc i64->i32` ("the types no longer fit after this, which only the lowering sees"), marks
  compares with a target-private bit in the shared header (`VirInsnFlagLowHalf = 16`, the value of
  `VirInsnFlagInb`, `include/vir/vir.h:318`), then runs `dead_values_remove` and `function_compact`.
- AGENTS.md: a target's VIR passes are rows (`VirbuildPassFlagTargetX64`). As written it has no
  -fvir-passes time, no bisect, no verifier (it could not pass one), and every lowering fold that reads
  an operand's type must now know the type may lie: 970b343b0b alone adds three guards
  (`x64_vir_carry_follows`, `compare_size`, `x64_vir_flags_are_of_result`'s new `value`).
- Fix: keep VIR typed and give the allocator the alias instead ("v lives in its operand's register",
  as it says arm64 does for i2p/p2i), or at least make it a row that runs last with its own verifier
  exemption named.

**S5-A5 (medium) passes call passes**
- edb016e10e: `rotate_loops_run` ends in `join_blocks_run` + `blocks_reverse_postorder`
  (`rotate-loops.cpp:463-466`); 9f9d3715f8/fdee121241: `thread_branches_run` calls
  `parameters_trivial_remove` every round, then `join_blocks_run` and `dead_values_remove`
  (`thread-branches.cpp:504-511`); 5eb12fd817: `if_conversion_run` calls `join_blocks_run` between rounds
  (`if-conversion.cpp:592-597`). All rows declare `needs = 0, keeps = 0`.
- Harm: `-fvir-passes=-join-blocks`, per-pass times and --bisect do not see these runs; the order
  dependence is in three function bodies instead of the table, which already has 105 rows of which 11
  are `simplify`.

**S5-A6 (medium) edb016e10e is six changes in one commit**
- rotate-loops' new criterion, a new block order (`block-order.cpp:201-224, 252-255`, which makes
  `blocks_reverse_postorder` build dominators for every caller: switch-values, slot-promotion,
  condition-merge, unroll), the layout's rotation test, an allocator hint, `record_fallthrough_drop`
  rewritten for all targets, x86-64's zero idiom and shift flags. A regression bisects to all six.
- In it: `x64_record_is_alignment` (`arch/x64/codegen/zero-idiom.cpp`) recognises a loop alignment by
  `memcmp` of a raw record's text with "\t.p2align\t4\n"; a raw kind beside `X64RawUser` would say it.
  `enters_a_loop` is a fourth way to ask "is this a loop header" (loops.cpp, natural-loop.h, layout).
- `x64_zero_flags_dead` now returns true at any `jmp`/`ret` on the invariant "a compare and what reads
  it are lowered together" (also relied on in copies.cpp); nothing asserts it.

**S5-A7 (low) target tests in shared passes keep growing**
- ebbeee41d2 `induction-offsets.cpp:514`, 37e4978095 `simplify/rules.cpp:1086`, 746204a3ca (S5-A1): three
  more `f->target == X8664linux` on top of main's 14. KNOWN: TODO.md:311 lists passes that act on
  x86-64 only inside shared code.

**S5-A8 (low) thread-branches edits old instructions in place under an open Editor**
- `copy_make` writes predecessors' terminators, `readers_rename` operands and `f->debug_values[i]`,
  `meeting_arguments_add` `insns[t].c`, all on the old function while `vir::Editor` is open, whose
  contract is "rebuilt blocks appended, a replacement map, then canon" (`edit.h`). 0690abcb58 was a
  miscompile from the order of two such writes (a rename running on into the next argument list).
  The editor lacks "replace v by w in the blocks X dominates"; with it the pass needs none of this.

### OWNERSHIP

**S5-O1 (medium) debug values across the new edits are each pass's job**
- The editor owns line locations (`insert(in, origin)`) and the old records' order
  (`debug_value_from`, new in 9ceec703f3, which rightly replaces three private binary searches). The
  values themselves are kept by hand: `BlockCopy::debug_values_make` (also pushing straight onto
  `f->debug_values` for a record without a value, `block-copy.h:60-69`), `readers_rename`'s in-place
  rewrite (`thread-branches.cpp:340-352`: a variable whose value is not carried over silently becomes
  "none"), `LoopRounds::debug_values_add`, `unroll_debug_values`, and `x64_vir_copies_bypass`'s own
  loop (`folds.cpp:996-1000`). No test fails when a pass forgets; debug-coverage only counts, and
  edb016e10e lowered its expectation (S5-O3).

**S5-O2 (low) unroll's `Loop` is half saved shape, half scratch**
- dcac024a29. `batch_apply` restores `LoopShape` into `*loop` and relies on the early-exit fields
  (`exit_value`, `exit_region`) still being the ones of the only side-exit loop, which holds because the
  scan `break`s right after taking one (`unroll.cpp:1223-1236, 1287-1289`). A later edit to the scan loop
  breaks it without a compile error. Put those fields in the batch entry or assert `count == 1`.

**S5-O3 (low) expectation lowered with the change that needed it**
- edb016e10e: `src/test/debug-coverage/loop.c` `i=36` -> `i=34` on x86-64, explained in the message
  (the counter has no register behind the rotated loop). Acceptable, but it is a lost location, not a
  scope fact: clang keeps `i` there. Worth a TODO line.

### PERF

**S5-P1 (medium) one edit per round, search restarted from block 1, in four passes of this PR**
- rotate-loops (`ROTATE_LOOPS_MAX = 32`, `rotate-loops.cpp:442-460`, now for every loop with a short
  header, not the rare "a load leaves" case), thread-branches (`THREAD_ROUNDS_MAX = 64`,
  `thread-branches.cpp:492-506`, plus `parameters_trivial_remove` each round), induction-offsets
  (`IND_EDITS = 32`, `:742-752`), if-conversion (4 rounds, and `inner` is set by any converted block with
  one predecessor, `if-conversion.cpp:447`, so the second round nearly always runs). Each round is
  cfg + dominators + a scan from the first block + `Editor::finish` (canon of the whole function).
- n: rounds x function size; TODO.md's `x86_pcmpstr` function has 16 000 blocks and 514 loops. The same
  PR measured this pattern in unroll at 14-21 G instructions and fixed it there by batching
  (dcac024a29); the caps also mean loop 33 or branch 65 of a large function is compiled differently
  from the first ones.
- thread-branches additionally reads the whole function in `readers_find` (`:210-252`) for every
  candidate that needs a copy and then fails, again in every round.
- Fix: as dcac024a29: collect candidates that share no block, one editor session.

**S5-P2 (low) malloc per function in the allocator's tail**
- c72e117230 `alloc_stores_hoist` (`register-allocation.cpp:3821-3840`): `malloc(insn_count * 16)` +
  `calloc(blocks)` for every function with a loop (before: 4 bytes per instruction); 592d636a38
  `dying_reloads_mark`: `calloc(blocks * 48)` + `malloc(edit_count * 4)` for every function with a
  reload. The allocator otherwise works in the thread's reserved arrays (22.3).

**S5-P3 (low) c765f7d2f8 still visits every block per counter**
- now with an O(1) dominance test instead of reading the instructions: fine for sqlite (24.6 -> 19.9 G),
  but see S5-D2 for the O(subtree) form.

### MEMORY

No finding of weight. `vir::Edit` stays 12 bytes (`dies` took the pad byte). `unroll::Batch` is about
21 KB on the stack, not recursive. `StorePlace` is 16 bytes per instruction, freed at once (S5-P2).

### Scope of the PR (flag, not a defect)

- 4832cf8d7c / cf221aa439 / dd1a58e09c / 33fde25d1c are sema2 and test-harness work inside a VIR speed
  PR. cf221aa439 strengthens the check (programs with cxx-run-xfail are judged now; 3828 rows), it
  does not weaken one. ce89f5fd61's own `--bless` had silently dropped four rows of programs.tsv, which
  4832cf8d7c put back: a bless in a codegen fix should not be able to delete rows.
- ce89f5fd61 vs 083ae31118: the same code change (five lines in `vx_target_before_cold`), cherry-picked
  one minute later onto the speed-5 line. Differences: 083ae31118 adds only the new programs.tsv row
  (ce89f5fd61 also deleted four), and it carries five unrelated fixture renames
  (`rotate-loops/keep-never-*.vir` -> `change-short-header-*.vir`) that belong to edb016e10e, so at
  083ae31118 five fixtures are named "change" while the pass does not change them. The merge
  51f98d23f3 then brings ce89f5fd61 in as well (S5-C3).
- 970b343b0b ("five small rules of Skia's blitters") and 37e4978095: the rules are general ones
  (x+1 > y, shifted-out bits, store of the loaded value, flags of an nsw sum, a three-way compare as
  two setcc); only the names come from Skia. 970b343b0b also changes vir-equiv's memory log from
  "bytes written" to "bytes changed" (`interpret.cpp` `byte_changed`), needed for the dropped store and
  right as a notion of equivalence, but it is a change to the judge of every pass and deserved its own
  commit.

## Commit log

- 145250011f: read in full. S5-A3.
- c5cd02dd27: read in full. ok.
- dcac024a29: read in full. S5-O2 (and the model for S5-P1).
- c876226143: read in full. S5-A4.
- e775868524: read in full (effects/obj/print tables skimmed). S5-A3.
- ce89f5fd61 (#1619): read in full. ok; scope note (blessed rows away).
- 083ae31118: read in full. Same fix as ce89f5fd61; scope note.
- edb016e10e: non-test diff read in full, 30 fixtures skimmed. S5-A5, S5-A6, S5-O3, S5-P1.
- 4832cf8d7c (#1619): read. ok.
- cf221aa439: read. ok (strengthens); scope note.
- ebbeee41d2: read in full. S5-A4, S5-A7.
- dd1a58e09c: read. ok (TODO only).
- c07013287d: read in full. ok; fixed later by 746204a3ca on arm64.
- 9f9d3715f8: thread-branches.cpp read at the tip in full, fixtures skimmed. S5-C1, S5-D1, S5-D2, S5-D4, S5-A8, S5-P1.
- fdee121241: read in full. S5-D1.
- c72e117230: read in full. S5-P2; placement checked by the existing checker.
- 33fde25d1c: read in full. S5-D6; scope note.
- 592d636a38: dying-reloads.cpp and the x86-64 hooks read in full; the rest of copies.cpp's diff skimmed. S5-C2, S5-D3, S5-A2, S5-P2.
- 970b343b0b: read in full except interpret.cpp's surroundings. S5-A4, S5-D5; scope note.
- 5eb12fd817: read in full. S5-A5, S5-P1.
- 37e4978095: read in full. S5-A7; rule checked by hand, ok.
- 746204a3ca: read in full. S5-A1.
- 0690abcb58: read through the tip's code, diff only skimmed. S5-A8.
- c765f7d2f8: read in full. S5-D2, S5-P3.
- c20ee67b5a: read in full (tests skimmed). S5-C2, S5-D3, S5-A2, S5-A3.
- bef3c4389e: test only, skimmed. ok.
- 9ceec703f3: read in full, fixtures skimmed. S5-O1.
- merges 3eaf936c26, 61bf43a465, e2d4d30d54, 51f98d23f3 and cb64b66a3f: not read, except 51f98d23f3's programs.tsv (S5-C3).
