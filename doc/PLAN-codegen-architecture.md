# Code generation: fewer, more general mechanisms, and large C++ programs

Status (2026-12-29): CA0 to CA7 have run, and CA9 but for its last step.  The owner stopped the work here.  Left:

- V8 as a whole is not built with the inliner's histories (CA8): that `d8` is back near 47.5 MB of `.text`, from 75.5, is
  known of its worst file only.  Build it, compare the size, run `mjsunit` and the scripts of CA0.
- The 14 later rows of `simplify` (CA9, step 5) have not been gone through.
- The decision on CA8: profiles or link-time optimization first.

Two goals that turn out to need the same work:

1. The optimizer stops growing by one pass per benchmark.
2. Large C++ programs (V8, Chromium, WebKit) get faster and smaller code.  Their time is
   spread over thousands of functions without a hot loop, so it is the ordinary scalar code
   that counts, and how much of it there is.

It builds on the reviews of [24 December](REVIEW-2026-12-24.md) (VP-, XB- and S5-numbers below
are its track reports') and [25 December](REVIEW-codegen-2026-12-25.md).

## Where we are

### The optimizer

| | `c08a8e4ac0` (24 December) | main, 28 December |
|---|---|---|
| Files in `vir/pass/` (`.cpp`) | 64 | 101 |
| Rows of the pass table | 105 | 167 |
| Lines in `vir/pass/` | | +19,749, -1,690 |

The largest gains of these days came from general work: functions optimized before they are
inlined (`ddb26eec12`: tramp3d-v4 8.3 to 1.2 MB of text), type-based aliasing for C++
(`e4be69e9ca`: 1.7 to 1.3 times clang's cycles there), and statics that nothing writes
(`4b80a67801`).

Still open of the reviews' structural findings:

- **Promotion takes a slot only with one width a field** (VP-A1), so other passes prepare slots for it.
- **No shared loop analysis** (VP-D3).  Counter, step and trip count are found privately by the
  unrollers, `induction-offsets`, `pointer-inductions`, `step-compare` and the vectorizer, and
  since then by `search-loops`, `sorted-table`, `count-down` and `widen-counters`.
- **Lanes are found by five passes**: `slp`, `float-pairs`, `loop-pairs`, `pair-compares`, `load-sums`.
- **Target code in shared passes** (VP-A2): 23 passes in `src/vir/pass/` run in x86-64 rows only,
  and shared passes test `f->target`.
- **About 20 private "is it an integer constant" helpers** (VP-D6) beside `alias::integer_constant`.

### V8

Four files of V8 15.9.135 (`json-parser`, `scanner`, `preparser`, `scavenger`), with the port's own
flags (`-O3`), by a `v++` of 28 December and by clang 23.  Counted in the disassembly:

| | v++ | clang | v++ more |
|---|---:|---:|---:|
| Instructions | 190,765 | 118,056 | 72,709 |
| Register to register moves | 22,305 | 11,206 | 11,099 |
| Loads from and stores to the frame | 16,311 | 5,677 | 10,634 |
| Conditional branches | 22,478 | 15,191 | 7,287 |
| Calls | 9,932 | 5,197 | 4,735 |
| Jumps | 9,233 | 5,656 | 3,577 |
| Zero extensions of a register | 2,538 | 783 | 1,755 |
| ... whose result is only tested next | 1,148 | 4 | 1,144 |

- **Text: 1.52 to 1.69 times clang's**, by file.  The objects of 23 December were 2.4 to 3.1 times.
- **It is not inlining**: with `-fno-inline` on both sides `json-parser` is 1.45 times clang's and
  `scavenger` 1.55.
- **It is not loops**: `json-parser` without the unrollers and the vectorizer is 0.5% smaller.
- **Conditions pass through registers.**  In `Scanner::PeekAheadAhead` (11,683 bytes, clang 4,547) a way
  that knows the answer makes 0, copies it, extends it, tests it and branches.
- **Failure paths are not shared**: `json-parser` and `scavenger` have 1,505 calls of
  `__libcpp_verbose_abort`, clang's 139.  No pass merges equal blocks.
- **Branch hints do not reach VIR.**  `VirInsnFlagLikely` and `Unlikely` exist, but neither C's walker nor
  sema2 sets them from `__builtin_expect` or `[[likely]]`; `vir/layout.cpp` is their only reader.
  `cold-blocks` is the last row, so the inliner and the passes before it do not know what is cold.
- **Fetching instructions costs**: `d8` built on 23 December, on a short script of parsing, JSON,
  regular expressions and garbage collection, loses 33% of its dispatch slots to the front end of the
  processor and 29% to the back end (Zen 5).  The code has shrunk since, so this is an upper bound.

How V8 as a whole compares with clang's in time is in CA0.

## Rules while this plan runs

1. A new pass replaces an existing one, or helps two programs that have nothing to do with each other;
   its pull request names them.
2. A gap in one benchmark is first explained by which general mechanism missed it.  The answer goes to
   the step below that owns the mechanism.  A narrow pass is the last resort.
3. A step that generalizes deletes what it replaces in the same pull request, or the next one.
4. Miscompiles are fixed at once, whatever the step.

## Steps

The targets are proposals, set from the table above; CA0's measurements may move them.

| Step | What | Done when | Status |
|---|---|---|---|
| CA0 | Measure large programs | the numbers are a `vtest` suite with limits that only go down | done |
| CA1 | Conditions stay conditions | zero extensions that are only tested: under 100 (1,148) | done: 110 in ten files, from 2,956 |
| CA2 | Cold code | calls of `__libcpp_verbose_abort` at most 1.5 times clang's (10.8) | done: 1.04 over ten files |
| CA3 | The allocator's costs | frame accesses and moves at most 1.5 times clang's (2.9 and 2.0) | stopped at 1.95 and 1.51; what is left would be more rules for one loop |
| CA4 | One promotion of slots | the preparing passes are deleted | done, but for the rows below |
| CA5 | One loop analysis | no pass finds a counter by itself | done; the forest is not cached, by measurement |
| CA6 | One pass for lanes | four of the five passes are deleted | done |
| CA7 | Target costs behind one interface | no `f->target` in `src/vir/pass/` | done |
| CA9 | The code itself | fewer lines, one owner for each job, the same output | in progress |
| CA8 | Profiles and link-time optimization | decided on, after CA3 | proposed below; the owner decides |

Over CA1 to CA3: at most 1.25 times clang's instructions in the four files (1.62).

### CA0: measure large programs

- **Done**: `vtest code-size` (`doc/TESTING.md`, "Code of large programs"), ten files of V8 at `-O2`.
  On 29 December, v++ / clang:

  | | instructions | moves | frame | branches | jumps | calls | zero ext. | only tested | aborts |
  |---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
  | v++ | 820,930 | 123,595 | 75,480 | 76,777 | 35,146 | 53,892 | 7,300 | 2,956 | 22,929 |
  | clang | 441,765 | 53,683 | 19,614 | 50,088 | 19,677 | 23,212 | 2,894 | 6 | 2,846 |
  | ratio | 1.86 | 2.30 | 3.85 | 1.53 | 1.79 | 2.32 | 2.52 | | 8.06 |

  The ten are worse than the four files above (1.62): these counts are at `-O2`, those at `-O3`, and
  `js-objects`, `elements`, `runtime-object` and `mark-compact` are at 2.0 and more.
- **The compiler's own cost**, user instructions for one SQLite source (3.55.0), measured with the builds of the day:

  | | 15 Dec | 17 Dec | 19 Dec | 21 Dec | 23 Dec | 29 Dec |
  |---|---:|---:|---:|---:|---:|---:|
  | `-O0`, billions | 4.4 | 4.3 | 4.2 | 4.2 | 4.2 | 4.2 |
  | `-O2`, billions | 11.7 | 12.2 | 11.2 | 11.2 | 11.2 | **24.3** |
  | text at `-O2`, KB | 1,502 | 1,504 | 1,504 | 1,504 | 1,504 | 1,578 |

  The optimizer's cost more than doubled in the week the passes were added, all of it above `-O0`.  A quarter is
  `canon`, which every pass that changes something is followed by; the rest is spread over analyses that each
  pass makes again (CA5).
- **`d8` by `v++` against `d8` by clang 23**, 29 December, the same sources and flags, `--single-threaded --jitless`,
  user mode, in millions (cycles are noisy, the machine is shared):

  | script | instructions, morning | now | clang | cycles, now | clang |
  |---|---:|---:|---:|---:|---:|
  | parsing | 1,193 | 1,165 | 1,006 | 310 | 266 |
  | garbage collection | 8,372 | 8,371 | 7,549 | 1,934 | 1,806 |
  | JSON | 4,548 | 4,118 | 3,291 | 907 | 799 |
  | runtime functions | 5,752 | 5,261 | 4,700 | 1,138 | 1,129 |
  | Ignition | 1,355 | 1,354 | 1,350 | 178 | 176 |

  JSON was 43% behind in cycles and is 13%; its misses in the instruction cache went from 16.3 to 8.1 million (clang
  4.3).  `.text` is 47.6 MB (49.7 in the morning), clang's 34.5, or 28.7 with `--icf=all`.
- **What the comparison found**, each one rule for all programs and none a new pass:
  - a closure passed as an `i64` piece was not inlined where the callee has a pointer;
  - the members of an explicitly instantiated template were taken for replaceable, and never inlined;
  - a switch counted as one instruction for the inliner, whatever its cases;
  - `-fstack-protector` guarded 76,614 functions where clang guards 2,312.  Fixed after the numbers above, which do
    not have it yet.
- **Looked at and left**:
  - tables of addresses in `switch-values` (it makes tables of integers only): clang has them in 128 of V8's functions,
    most of which name something for a message.  They would need a VIR instruction of their own;
  - the large switches of Maglev's graph processors: their cases are calls of different instantiations, not equal
    blocks, so `merge-blocks` has nothing to merge.  Most of each case was the check of the canary;
  - an epilogue behind a last tail call that nothing reaches: 606 functions.
- **Open**: `vlink --icf` for ELF (TODO.md), 5.8 MB of clang's `.text` and no difference in its speed; and jump tables,
  5,301 in `d8` before the switch's cost was counted, 2,854 in clang's.

### CA1: conditions stay conditions

- **Done.** Why the case in `Scanner::PeekAheadAhead` survived: the relay between the constant and the branch
  extended the `bool` again, and so did the block of the branch, in front of its compare with 0;
  `condition-merge` took one step in the last block and none in a relay.  It now evaluates up to four steps in
  each, and where a predecessor passes a compare made for the branch, that predecessor branches on the compare
  itself.  The row `simplify-merged`, which folded what it left, is deleted.
- **Done.** A zero-extended byte that is only tested is tested as a byte on x86-64 (`testb %al, %al`), and a compare
  that a narrow value's range decides is a constant (an `unsigned short` below 0, in V8's templates over element types).
- What it was worth: only-tested extensions 2,956 to 110, all extensions 7,300 to 4,706, but instructions 1.86 to 1.84
  times clang's.  Conditions are not what makes V8's code large: calls, moves and the frame are (CA2, CA3).
- **Done**: one jump threading.  `condition-merge` had a second one; it only joins now, and `thread-branches` in front of it
  owns every branch that a way in decides, by a constant (through steps and relays) or by an earlier branch.  It
  jumps past a block that only tests (`jump-past-tests.cpp`) and copies one that does more; `condition-chain.h` is what both
  know of constants.  Four cases that neither did are done, two of them `keep-todo` tests.
  The copies met a clamp (`x < lo ? lo : x`, then `> hi`) before if-conversion did, and a vectorized mixer became
  scalar.  So a constant that a triangle chooses is a value, not a way: if-conversion owns it (`way_is_choice`).
  Ten V8 files: 565,959 to 566,067 instructions; `scanner` is 3% larger (limit 1.71 to 1.76), as its blocks behind a known value are copied.
- A `bool` keeps "0 or 1" through parameters, calls' results and loads, so that it is tested without
  being extended.
- A comparison whose only readers are branches is not made a value, also through a parameter.

### CA2: cold code

- **Done**: sema2 sets the branch flags from `__builtin_expect`, `[[likely]]` and `[[unlikely]]` of an `if`.  Not
  taken: `__builtin_expect_with_probability`, the attributes on loops and `case` labels, and C's walker (legacy).
- **Done**: `cold-blocks` runs when sema2 is done with a function, so coldness is known before inlining, a copy
  keeps its marks, and again at the end for the layout.  A block is cold behind an unlikely branch too.
- **Done**: in a cold block the inliner takes only what is about the size of its call
  (`INLINE_COST_COLD_MAX`), and the vectorizer and the two loop unrollers with branches or two rounds nothing.
  Worth less than expected: calls 1.56 to 1.55 and branches 1.31 to 1.28 times clang's, instructions the same at 1.61.
  `scanner` is larger (1.67 to 1.90): its hot loop now keeps its values in registers that a call loses, and the
  moves around calls stand in the unlikely blocks (frame accesses 4.61 to 3.1).
- **Done**: equal cold tails are merged (`merge-traps`, now `merge-blocks`): blocks that trap and do the same.  Instructions 1.84 to 1.68
  times clang's, calls 2.32 to 1.65, reports 8.06 to 2.62.  With debug information too: the report is of the first
  copy's line.
- **Done**: what the program promises is used.  A reference parameter is not null and aligned for its type
  (`param nonnull align N`), and `__builtin_assume`, `[[assume]]` and `__builtin_unreachable` are branches to
  `trap unreachable`, which the simplifier reads as any branch and `assumptions` then drops.  Most reports left were
  two alignment checks of libc++ that clang proves from these.  Reports 2.62 to 1.39 times clang's (the
  goal was 1.5), instructions 1.68 to 1.61.
- A function's cold blocks in `.text.unlikely`, if CA0 shows front-end stalls after the rest.

### CA3: the allocator's costs

- One estimate of how often a block runs, from loop depth, the branch flags and coldness.  Eviction,
  spill places and the choice of a register read it, in place of the rules with fixed numbers.
- A value has a home register, so that what was evicted in a loop comes back to the same one.
- Moves: two-address operands and parameters are hints the allocator knows before it assigns.
- **Counted** (`elements`, `js-objects`, ours and clang's): stores and loads that save and restore registers are as
  many as clang's.  Too many are copies whose source is dead behind them (a value given a second register),
  moves on edges, and accesses of slots that clang has in registers: it takes the address of a slot 862 times in `elements`,
  we 5,884.  The last are CA4's, not the allocator's.
- **Done**: on x86-64 what reads a pointer cast to a number, or back, reads the original (as arm64 did): one register, no copy.
- **Done**, found on the way: every atomic operation was sequentially consistent, whatever order was asked for, so
  each store of a tagged field in V8 was a locked `xchg` (2,061 in `elements`, none by clang).  Loads and
  stores have their order now.  Read-modify-write operations do not, which costs on arm64 only.
  With the casts: moves 2.26 to 1.91 times clang's, instructions 1.61 to 1.55.
- **Done**, found on the way: `memcpy`, `memmove` and `memset` of a few bytes were calls but for small copies, and with
  `_FORTIFY_SOURCE`, which distributions turn on, every one was (`__memcpy_chk`, 4,145 in `elements`).  `memory-calls`
  does them all in one place and took the simplifier's rule; `default-cases` keeps V8's `MemCopy`, a
  switch over 17 sizes, one call.  Calls 1.55 to 1.33 times clang's, frame accesses 3.88 to 3.54,
  moves to 1.83, instructions to 1.52.  `json-parser` and `mark-compact` are 1 to 2% larger than before it (1.42 to
  1.45, 1.63 to 1.64): moves in place of calls.
- **Done**: callee-saved registers are pushed (a byte or two) where each was a store to `rsp + n` (five), and
  popped at each return.  Text of `elements` 1,243,766 to 1,185,826 bytes, `js-objects` 131,286 to 124,715,
  `scavenger` 153,965 to 146,419: 5% less, for as many instructions.  The frame accesses that
  are left are spills and slots, 2.10 times clang's.  (Functions with landing pads keep a frame from
  `rbp` and store.)  The text is still 1.45 to 1.9 times clang's.
- **Counted**: what the code has more of than clang's, over the functions that both have in `elements` (234,307
  and 164,492 instructions).  It is not mainly the allocator:
  | kind | v++ | clang | why |
  |---|---|---|---|
  | moves between registers | 34,459 | 18,037 | calls' arguments, edges, two-address operands |
  | a constant to a register | 12,029 | 2,127 | a `switch` whose cases only choose a number: clang has a table |
  | `jmp` | 16,499 | 7,570 | the same |
  | `sub` | 8,873 | 859 | addresses computed as integers (done, below) |
  | `and` | 7,798 | 3,326 | `x & 1` for a branch into a register, where `test` does |
  | `or` | 5,676 | 1,812 | `base \| offset`, which V8 states is a sum (`V8_ASSUME` in an accessor: `assumptions` drops it before the accessor is inlined) |

  And 724 functions (27,759 instructions) are only in ours: clang inlined them.  Moves whose target has the
  value already are 251 of 263,080, so a pass for them is not worth it.
- **Done**: `integer-addresses`.  `i2p (x + c)` is `ptradd (i2p x exposed), c`, so that every pass and lowering
  that folds addresses sees V8's tagged pointers.  Ten files 1.51 to 1.49 times clang's instructions, `js-objects`
  1.42 to 1.36.
- **Done**: `merge-traps` is `merge-blocks`.  Blocks that return the same, or jump to one place with the same
  values, are one too: `return false` in the many places of an inlined function was a move and a jump for each.  The
  last copy stands for the others, so that jumps go forward.  Ten files 1.49 to 1.45 times clang's instructions,
  jumps 1.97 to 1.70, `elements` 1.54 to 1.44.
- **Done**: a pass can make a table.  `data w0, w1, ...` is an operation with its words in it (`doc/SPEC-vir.md`):
  passes read what is in it, the inliner copies it, and `codegen/function-data.cpp` places it when the function is
  lowered.  `switch-values` makes one of cases that choose numbers, for C and C++ on every target; the C front end's
  own version, which C++ never had, is deleted.  With it came what no pass did: a `switch` and a `select` on a
  constant, `x & 0`, `x % 1`, `(x + y) - y`, `(x - y) == 0`, a tag taken off a pointer and put back.  Ten files 1.45
  to 1.37 times clang's instructions, `elements` 1.44 to 1.29; the functions that only our `elements` has went from
  25,732 instructions to 7,882.  Not yet in a table: floats, and holes whose default is somewhere else.
- **Done**: `test`.  A masked value that only a condition reads is `test`, with a register or an immediate, where it was
  an `and`: no copy of a value that lives on.  A field's shift goes into the mask.  Ten files 1.37 to 1.36 times
  clang's instructions, moves 1.69 to 1.61.
- **Done**: the inliner asks what LLVM's does.  Every C++ member function, template instance and `constexpr` function
  had the larger limit; it is for those written `inline`, and those nobody wrote (`PrebuiltFunctions::inline_written`).
  `vir/block-frequency.cpp` estimates how often a block runs: a call that fewer than 2 % of the caller's calls come to,
  as in an arm of a large `switch`, is inlined only if that is not longer than the call.  An `always_inline`
  function's own calls are decided where it ends up.  A pointer as a number, and the end of a block behind a call that
  does not return, cost nothing.  The allocator is to use the same estimate.  Compile time: 1 % more instructions.
- **Done**: an assumption outlives the function that makes it.  `load ... zeros N` keeps what `V8_ASSUME` says of the
  cage's base, so the functions that inline the accessor neither test it nor compute base | offset in a register.
- **Done**: `switch-tree`.  A `switch` with one gap too wide for a table was a compare for each case, on x86-64 and
  arm64; it is a search over its tables now, for every target.
  The three together: ten files 1.36 to 1.32 times clang's instructions, `mark-compact` 1.51 to 1.38.
  Three limits went up and are to come down again: `scavenger` (1.46 to 1.51) and `runtime-object` (1.38 to 1.43),
  which inline less than before and as much as clang, and tramp3d's instructions run (1.25 to 1.31), likewise.
- **Done**: three of the allocator's rules.  A value made for a block parameter goes to the register that parameter's own
  hint names (1,000 moves in ten files).  A value live around a loop crosses a call only when one is in it, not when
  one lies between in the order of the blocks.  A value's stores become one where a block that dominates them runs
  no more often than they do together (`block-frequency.cpp`), which replaces the rule by loop depth.
  Spills are 42,900 to 41,300 accesses only: the most are of values that a call too many made live across it, not
  of a bad choice of register.
- **Done**: calls that are not needed.  The inline members of a class with an explicit instantiation declaration
  (`extern template`) have their bodies for inlining, as clang's: V8's `FactoryBase<Factory>` and hash tables, libc++'s
  string and streams.  `elements` had 255 calls of one accessor that returns `this`.  A function whose body has no
  `ret` never returns, and what is behind a call of it goes.  Ten files 1.32 to 1.31 times clang's instructions, calls
  1.22 to 1.20, jumps 1.45 to 1.41, at no cost in compile time.
- **Done**: `cmov` is made over the value that dies there (a constraint flag, "over the second or third operand", that
  the allocator follows and hints through): copies in front of a `cmov` in three files 1,366 to 197.  In `simplify`, what
  only changes bits that a truncation or an extension drops goes (V8's cage base under a small integer), and an atomic
  load of fewer bytes is known to be zero-extended.  Ten files 1.31 to 1.29 times clang's instructions.
- **Done**: loops that call.  "The loop calls" asked for one call that dominates the back edges, so a loop with a call
  in each arm of a branch counted as one without; it now asks the block frequencies (five rounds of eight).  At such a
  loop's head, values from before it that are read less often than a store and a load a round leave the registers
  that a call keeps to what the loop changes.  A join's entry state drops what most ways would have to load, and a
  merged value that the next join only passes on to a reader stays in its register.  Frame accesses 2.14 to 2.01 times
  clang's, moves 1.50, instructions 1.29.  What is left is in slots with several stores and a load in many places: the
  marking loop inlined whole (a sixth of `mark-compact`), and slots that clang promotes (CA4).

- **Done**: jumps out of a scope that go to one place destroy its objects on one path (`leave_by_gotos` in sema2's
  lowering): every `return`, `break` and `continue` had a copy of the destructors of all that was alive.  Three functions
  with early returns made 13 destructor calls, now 6 (clang 5).  `runtime-object` 1.37 to 1.20 times clang's
  instructions, `js-objects` 1.26 to 1.23, ten files 1.29 to 1.28.
- **Done**: an atomic load or store of a slot whose address goes nowhere is a plain one (`promote`), so V8's flags are
  in registers.
- **The target of 1.5 for frame accesses is not reached (1.95), and what is left is narrow.**  The largest part is
  `mark-compact`'s marking loop, one function with everything inlined: 1,533 accesses, clang's 149.  Two values that
  each inlined loop reads are loaded again behind each call (250 times each), as the registers that a call
  keeps go to what the loop changes (above); three that change at each join are stored in front of each loop that
  does not read them.
- **Tried**: weighing a value over the whole function at each loop's head would not help, as this plan said it
  would.  The rule there compares reads with a store and a load a round, and every inlined loop asks the same: the number
  of loops is on both sides.  With its threshold at 0, 1, 2 (now) and 4 the ten files have 46,746, 45,701, 45,725 and 45,717
  frame accesses.  The choice of register is not where they come from; what is in slots, and how much is alive at once, is.

### CA4: one promotion of slots

Promotion divides a private slot's bytes by its accesses and rewrites each access to the
parts it touches, `memcpy` and `memset` among the accesses, as LLVM's SROA.  To delete:
`slot-copies`, `slot-halves`, `pair-loads`, `merge-slot-stores`, the early `overwritten-stores` and the slot
cases of `vector-elements` and `vector-constants`.  `promote` has five rows today; the aim is two, before and
after the simplifier.

**Counted on 29 December**: after today's passes `elements`, `runtime-object` and `mark-compact` have 5 private slots
left (of 1,126); the others' addresses go to calls.  So this step was expected to make no program faster: it is for less code and
fewer rows, and comes after the steps that are for the output.
- **Done**: five repeats go (`merge-slot-stores-freed`, `promote-freed`, `simplify-freed`, `slot-halves-unread`,
  `promote-unread`): no test, no benchmark and no V8 file changed.  Three rows of `promote` are left.
- **Done**: `pair-loads` and `slot-halves` are promotion (875 lines out, 616 in, over all of `vir/`).  Accesses that
  overlap are a group that is settled as a whole: one mixed integer, one value whose parts are read, or pieces that a
  wide load joins and a wide store parts, a vector among them.  A vector that is written whole and of which more
  than the lowest 4-byte integer is read stays in memory, as do vectors of 32 and 64 bytes filled by less than 16.
  It is not that no program is faster: 14,337 functions of Skia that make the same calls as before went from 625,267
  to 624,517 instructions, and `SkM44`'s `MapRect` lost 299.  V8's files are as they were to within 0.5 %.
  Compiling `elements` takes 2.0 % fewer instructions, `mark-compact` 0.8 %, SQLite the same.
  Three faults came out by it, none in promotion:
  - `guard-loops` did not know its own guard when the first test computes (`0 + 8 <= n`), and made 32 of them.
  - `byte-swap` is `byte-order`: a number put together from the bytes of another is that number, and a byte four times
    is a product.  It runs where the members of a struct first are values.
  - 8 bytes put together from constants are a constant, an element put where it is already is nothing
    (`simplify`), and a mask of 4-byte lanes is known through a `bitcast`.

- **What stays, and why** (each row left out over 433 files of Skia and V8, 1,141,909 instructions):

  | row | without it | what it is for |
  |---|---:|---|
  | `slot-copies-again` | 0 | deleted |
  | `promote-sunk` | +12 | a global that `sink-loop-stores` keeps in a slot for the loop |
  | `slot-copies-merged` | +36 | a pattern of sixteen lanes stored one by one, then copied |
  | `merge-slot-stores` | +167 | constants and equal elements stored in pieces, of slots that stay as well |
  | `slot-copies-simplified` | -1,329 | copies seen after inlining: `SkM44` 206 shorter, `SkMaskBlurFilter` 1,610 longer |
  | `overwritten-stores-early` | +2,572 | a constructor's stores under a copy of the whole object; 123 files |

  (Counted before CA9, which took the three rows of `slot-copies` away.)

### CA5: one loop analysis

A forest with, for each loop, its preheader, latches, exits, and counters (start, step, bound, test,
width, trip count), cached under a bit of `f->valid` and dropped by edits like the dominators.
The passes move to it one by one, `count-down` and `widen-counters` first, the vectorizer last.
With it, slot escape is cached the same way (VP-D4), and the constant helpers become the
shared one.

Status (2026-12-29): started.  `vir::cfg_build` says whether a function has a loop, and the 31 passes on loops
(`VirPassLoops`) are not run on one that has none; the verifier runs them and holds them to changing nothing.
The objects are the same.  Compiling costs 0.1% to 0.2% less (SQLite `-O2` 23.10 to 23.07 G instructions, V8's
`elements` 41.80 to 41.71 G), so what a pass costs is not in looking for loops: in SQLite's `-O2`
the pipeline is two thirds of the time, `canon` 18% and lowering 14%.

Tried and dropped: not reducing, before the inliner asks, a function that no other one names.  `elements`
compiled 2.5% cheaper, but five `asm-shape` and `vir-shape` tests failed.  Such a function goes through the rows from `canon` to
`if-conversion` twice, and the second time finds what the first left.  Each of the five shows a row that stands
too early; when those are found, the second run can go.

The passes read an integer constant (`alias::integer_constant`, `alias::signed_constant`) and what a round adds
to a header's parameter (`loop_step`) in one way each.  The second found an empty loop that `new char[n]()` left behind.

Counters whose step is any value from outside the loop: `strided-indexes` makes `p[i * stride + k]` an addition a round.
It is a pass of its own, on the shared `LoopFinder` and `loop_step`; `induction-offsets` keeps the constant scales, whose
question is what an address can multiply by itself.  `tramp3d-v4` runs 9% fewer instructions at `-O1` and `-O2` (0.90 and
1.17 times clang's, from 0.99 and 1.29), and its limits go down to 0.91 and 1.18.  The other speed programs, the V8 files and
SQLite are as they were; compiling SQLite costs 0.2% more.  Its cycles are not measured: the machine was busy.

Which block holds a value, whether one dominates another and whether a value is from outside the loop are asked in one
way each too (`vir::block_holding`, `vir::block_dominates`, `LoopFinder::is_outside`; twelve copies went).

Not done, by measurement: the forest under a bit of `f->valid`, and slot escape beside it.  All of the finding of loops
is 0.7% of the instructions that compile SQLite at `-O2` and 0.25% for `elements`, slot escape 1.6% and 1.0%, of which a
cache saves a part and needs rules for when it is dropped.  `canon` was 23% for SQLite: 22,480 runs over 20.6 M VIR
instructions, nearly all behind a real change, at 257 machine instructions each.  A quarter of that looked up source
locations for each instruction, which it does at the start of a run of them now (SQLite 1.4% less).

Tried and dropped, for the loops of stride 1 in `tramp3d-v4` that clang runs as vectors: the vectorizer asks whether the
stride is 1, but the stride is loaded in the loop then.  Rows that hoist loads and values in front of the vectorizer make
the program run 625 M instructions for 619 M, with `guard-loops` in front of them 782 M.  The order of the rows is not
what is missing: the loop has to be known as one of stride 1 before it is given its shape.

### CA6: one pass for lanes

`slp` gets more places to start from: sums (`load-sums`), a loop's parameters (`loop-pairs`), pairs of floats
(`float-pairs`), chained compares (`pair-compares`), with one cost model.  Each of the four is
deleted when its shape tests pass without it.

Measured (2026-12-29), functions changed at `-O2`:

| | llvm-test-suite's programs | six V8 files | 448 files of Skia |
|---|---|---|---|
| `slp` | 119 | 0 | 42 |
| `load-sums` | 100 (all in Adobe's `loop_unroll`) | 0 | 0 |
| `float-pairs` | 4 | 0 | 208 |
| `loop-pairs` | 0 | 0 | 4 (`SkRect`, `SkPathPriv`) |
| `pair-compares` | 0 | 0 | 7 (`SkRTree`, `SkClipStack`, ...) |

So none is only deleted.  `float-pairs` comes first, half a vector as a group of `slp`, since it is used most and
`loop-pairs` starts from the same pairs; then `loop-pairs` and `pair-compares`, whose few loops are Skia's hot ones; `load-sums` last.
Skia's numbers are taken before and after each.

- `float-pairs` is a group of two lanes in `slp`, half a vector, with two more places to start from (what four stores
  leave, a join to 8 bytes) and one more source (lanes of a vector that was there); 527 lines went and 200 came.  It
  now takes a sum beside a difference, and loads in front of a store that may be to them.  Skia's 454 files: 660,220
  instructions became 660,072 before four floats from apart were joined as two pairs (3 instructions, as the cost
  says, where it was 10).  Compiling SQLite takes 0.2% fewer instructions.
- `loop-pairs` is a start of `slp`: what the latch passes for two parameters, which are lanes in its graph.  663 lines
  went and about 480 came.  New with it: two doubles, a sum with its operands exchanged, and selects by compares that
  are alike as lanes, in straight code as well.  Loads that a scalar operation takes from memory are counted lane by lane.
  Skia's 454 files: 659,943 to 659,724.
- `pair-compares` is a start of `slp`: two compares alike that an `and`, an `or` or a branch joins.  525 lines went and
  about 270 came.  New with it: one number against both sides, a value read again behind the test, one side from in
  front of the loop.  Skia's 454 files: 659,724 to 659,593, `SkRTree`'s search is 4 instructions shorter.
- `load-sums` is a start of `slp`: the terms of a sum of integers, four (or two) computed alike as a group, whatever they
  are computed by.  `slp` and `pair-stores` run behind `factor-sums` now: a common factor taken out first is one product, and
  as lanes `loop_unroll` took 40% more cycles.  Fhourstones' `trans.c` is 9 instructions shorter, Skia's
  454 files 12; SQLite, tramp3d and `loop_unroll` have the length they had.

The four passes had 1,973 lines and `slp` 1,266; it has 2,452.  Compiling SQLite takes 0.9% fewer instructions than
before the first of them (22,773 M, now 22,570 M), V8's `elements` 0.3%.

### CA7: target costs behind one interface

What a pass wants to know of the target (immediates of a store, the widest vector, addressing
modes, the cost of a product) is a record in `PassContext` that the target fills in.  Passes that make a target's
own shapes move to `arch/x64/vir/`.  arm64 then gets the shared passes with its own
numbers.  Goes along with the other steps: a pass is moved when it is touched.

**Done on 29 December.**  The record is `vir::TargetTraits` (`src/include/vir/target-traits.h`), one row per target, found by
the function's target; `PassContext` keeps what an option or the tuning says.  17 files asked which target it was, at
24 places; each asks for a fact now (`scaled_addresses`, `wide_immediates`, `loop_values`, ...), and `vtest --check
layering` refuses a target's name in `src/vir/pass/`.  Output identical: 15 objects for x86-64 and 12 with `-g`, 1,620
files for arm64, 416 for WebAssembly.
- No pass moved: `address-clone`, `address-offsets`, `row-offsets` and `scaled-indexes` need scaled addresses, not x86-64,
  and x86-64's own were in `arch/x64/vir/` already.
- Left: `slp` runs where the row says `slp`, because its costs are x86-64's numbers in the pass; for arm64 they go into
  the record.  The vectorizer makes some x86 instructions (`psubusw`, `psadbw`, `punpck*`) through `x86_operator_code`.

### CA8: profiles and link-time optimization

Chromium's release builds use both.

**Measured on 29 December, as point 1 below asks before anything is written**: `perf` on `d8`, by `v++` and by clang
without a profile, over CA0's scripts.  90 % of the instructions run are in 87 to 311 cache lines (at most 19 KB), and
stalls of the front end are 3 to 18 % of the cycles, in millions of cycles 57 (clang 52) for parsing, 120 (88) JSON, 131 (133)
garbage collection, 110 (217) runtime functions.  So the third of the slots that was the reason for a profile's
layout is not there on these scripts, and hot code is not what the estimate calls cold.  What clang has and we have
not is functions inlined: two of the inliner's rules were missing, and need no profile:

- **Done**: a callee is weighed as the call's constants leave it (`SiteConstants` in `vir/inline.cpp`, LLVM's CallAnalyzer):
  `InitializeJSObjectFromMap(..., mode)` is a few stores for each mode that is written.
- **Done**: `-O3`'s limits, 250 for a call and 525 for one in a loop of a loop, where `-O2`'s were used at both.  V8 is built
  at `-O3`.

- **What these two cost, and the ten files did not show**: a whole `d8` went from 47.5 to 75.5 MB of `.text`, 28 MB of it in
  196 functions of Turboshaft.  Its reducers call each other with a constant for the kind of operation, so each copy was
  judged small, and only direct recursion was stopped: wrappers of 56 instructions held 434 copies.  A call now knows
  which functions' copies it is from (`Histories`, LLVM's inline history), which took the rule for direct recursion's place.
  `block-instrumentation-phase` went from 30.0 to 1.2 MB, and is the eleventh file of `vtest code-size`.
- **Measured on that `d8`**, before the histories, `v++` before both / after / clang, in millions of cycles: parsing 309 / 289 / 273,
  JSON 901 / 900 / 804, garbage collection 1,921 / 1,904 / 1,819, runtime functions 1,115 / 1,092 / 1,092.  `mjsunit`: 9,416 of 9,416.

**Counted** in nine of the ten files of `vtest code-size` at `-O2` (without `json-parser`, which
needs `-msse3`), 523,497 instructions with 24,803 calls:

| calls | | |
|---|---:|---:|
| to a function in the same file | 6,403 | 26 % |
| to one in another file | 16,056 | 65 % |
| ... of at most 64 bytes | 1,166 | 5 % |
| ... of at most 128 bytes | 3,089 | 12 % |
| through a pointer or a virtual table | 1,703 | 7 % |

The sizes are of a V8 built on 2 December with little optimization, so the small ones are too few.  The commonest
callees elsewhere are cold or large: `V8_Fatal`, `ExtendAndCreateHandle`, the write barrier's slow path.  Counted are
places in the code, not how often they run; no profile has been taken, and nothing here says what either would gain in
time.

**Proposed**, in this order:

1. **Profiles first**: the owner's decision, and the measurement above took away the reason given here for it.  It was: a third of the processor's slots were lost fetching instructions, which is what a
   profile's layout is for, and there is one place to read it: `vir/block-frequency.cpp`, whose estimate the inliner,
   the allocator and `switch-tree` ask already.  Before any of it is written: `perf` on a `d8`, to see how much of the
   time is in code that the estimate calls cold.
2. **No link-time optimization now.**  Inlining across files reaches 5 to 12 % of the calls, and it costs what vroom
   sells: compiling in parallel, one file at a time.  `JSTypedArray`'s and `MemoryChunk`'s small members (539 and 324
   calls) show that it is not nothing.  To take up again when V8 is within 1.1 times clang's instructions without it.
3. **Virtual calls: nothing beyond a file.**  Those of a `final` class or function are direct already.  A class with one implementation in the program needs the program, so it
   comes with 2.

### CA9: the code itself

The branch that did CA0 to CA7 made the output better and the code larger: from `03ddbb23d8` to `b4dad3da48` the passes went
from 99 files to 98 and from 168 rows to 162, but `src/vir`, `src/codegen`, `src/arch` and `src/include` grew by about 1,460
lines, `slp.cpp` from 1,266 to 2,461, `slot-promotion.cpp` from 1,332 to 1,769, `register-allocation.cpp` from 4,644 to 4,864.

**The test for this step**: fewer lines and clearer ownership, with the generated code unchanged or each difference
explained.  A step here is not judged by what it gains in the output.

1. CA3 stops: no more rules in the allocator for frame accesses.
2. `register-allocation.cpp` and `slp.cpp` become parts with one responsibility each.
   - **Done** for the allocator: the driver and eleven parts in `vir/register-allocation/`, none above 625 lines, with what
     they share in `state.h`.  It is 245 lines more (headers and declarations), so it is ownership that it buys, not
     size.  The same objects, byte for byte: four V8 files, and SQLite at `-O0` to `-O3` on arm64 and `-O0` to `-O3` on x86-64.
     Compiling SQLite takes 0.3 % more instructions.
   - **Done** for slp: the driver and six parts in `pass/slp/`, none above 600 lines, checked the same way and on every
     test of `asm-shape`.
3. One jump threading: done under CA1.
4. `slot-copies` moves into promotion: **done**.  This plan had said that it was not worth the risk, since it saves no output.
   That was the wrong test: two passes decided how a slot is divided, and each had to know what the other leaves.
   Promotion's first step now divides the copies (`slot-promotion/copies.cpp`), and finding the fields is a part of its own
   (`fields.cpp`).  The pass, its three rows, its own record of the blocks and its exception for a class of two floats, which was
   for a pass that is gone, are deleted; `promote` has one row more (`promote-simplified`, where the copies seen after inlining
   were divided), as `slot-address-loads` behind it can only choose between slots whose copies are.  160 rows, from 162.
   The output differs in little: ten V8 files 570,830 to 570,596 instructions, 14,322 functions of Skia 646,451 to 646,631.
5. The rows that repeat a pass: the reason for each goes, then the row.
   - `slot-forwarding-joined`, `dead-stores-joined`: **gone** (158 rows).  They brought a pointer kept in a slot to its load once
     the blocks of inlined calls were joined; `promote-simplified` runs there now and takes such a slot whole.  Six V8 files
     454,712 to 454,773 instructions, 14,384 functions of Skia 658,558 to 658,565.

   - The first `unused-allocations` and `delete-loops`: **gone**, their second rows see all they saw and more.
     `simplify-peeled`, `dead-stores-again` and `dead-stores-moved`: **gone**, a later row does the same.  153 rows.  No program of
     `vtest speed` moves at `-O1` or `-O2`.
   - Tried and needed: `unroll-folded` (Dhrystone at `-O1`: 1.13 times clang's instructions without it, 0.53 is the limit),
     `delete-loops-hoisted` (`simple_types_constant_folding`: 1.26, limit 1.18), the first `vector-constants` (a table of 32 bytes
     at `-O1`), `lane-moves` and `lane-moves-late` (148 and 1,514 instructions of Skia), `join-blocks-inlined` (2,690 of six V8 files).
   - Open: the 14 later rows of `simplify`, most only run when the row before changed something; `unroll-folded` goes if `unroll`
     folds a loop's counter itself before it looks at the next loop.

## Order

Now: CA9, in its order.  Before it:

CA0 first.  CA1, CA2 and CA3 are what V8 needs and come next, in that order: each makes the next
one's numbers easier to read.  CA5 can go beside them, since it touches the loop passes only.  CA4 follows CA1, and CA6
follows CA5.

## How a step is verified

- As any change to code generation ([TESTING.md](TESTING.md)): the suites at `-O0` to `-O3`, `vir-equiv`,
  `vir-random`, and a shape test that fails without the change.
- `vtest speed` has no limit raised, except where the pull request says which and why.
- CA0's numbers before and after, in this document.
- `mjsunit` through the V8 port once a step, not once a commit.  First run on 2026-12-29, behind CA1 to CA7: ten of 9,416 tests
  never ended, by one miscompile that CA3 had brought to x86-64 (a switch over a pointer's bits).  With it fixed all
  pass.  The port runs them now, so the nightly does.
