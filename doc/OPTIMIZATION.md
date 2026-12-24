# Optimization levels

vcc has one code generator, **VIR** (`PLAN-vir.md`, `SPEC-vir.md`): the
shared walker builds an SSA function from the AST, VIR optimizes it,
allocates registers and lowers it to machine records, which a few clean-up
passes tidy.  Every function goes through VIR at every level; a function VIR
cannot compile is an error naming the function and the reason
(`vcc_cannot_compile_function`; the reasons are `codegen/vir/failure.h`).
The direct emitter that used to compile those functions is gone.  There are
no environment variables for optimization.

The levels are resolved in the driver (`src/driver/optimization.cpp`) into
`cc_opts.opt` (0-3) and `cc_opts.optimize`.  The options a level turns on are
one table, `CC_OPTIMIZATIONS` in `src/include/frontend/c/cc.h`.

## The levels

| Option | Level | Code generator | `__OPTIMIZE__` |
|---|---|---|---|
| `-O0` (default) | 0 | VIR with required construction passes | no |
| `-O1`, `-Og`, `-O` | 1 | VIR with the SSA clean-up passes (slot promotion, the simplifier, block joining, loop rotation and hoisting, address and increment rows) and local optimizations | yes |
| `-O2`, `-Os` | 2 | VIR with its optimization passes and the loop vectorizer | yes |
| `-Oz` | 2 | as `-O2` without the loop vectorizer (`-fvectorize` turns it on) | yes |
| `-O3`, `-O4` and up, `-Ofast` | 3 | as `-O2` (clang and GCC 12+ vectorize at `-O2` too) | yes |

`-Os` and `-Oz` also define `__OPTIMIZE_SIZE__`.  The one size-specific choice
is clang's: `-Oz` runs no loop vectorizer unless `-fvectorize` is given
(`src/test/asm-shape/x64-vectorize-oz.c`); otherwise their code is `-O2`'s.  `-Ofast` sets the level only: as with
clang, `-ffast-math` is its own option.  The last `-O` on the command line wins.

### -O0

VIR runs the passes required to construct and lower SSA. The optional
SSA clean-up passes (`VirbuildPassFlagFromO1` in `codegen/vir/pass-table.cpp`) start at `-O1`, as
clang's and GCC's do; unrolling, the vectorizer, `unroll-two` and the vector-element rows start at `-O2` (but `x86-vector-elements-below-o2` runs at `-O0` and `-O1`). The walker retains its existing
`-O0` folding and inlining rules.  At `-O0` and `-O1` one more row,
`fold-constants` (`vir/pass/simplify.cpp`, the simplifier's rules alone),
makes each pure instruction whose operands are all constants the constant it
computes, as clang's IR builder folds at every level: `-2.0 + x * (4.0 /
5000)` is one multiply and one add, not a negation, a conversion and a
division as well (`-fvir-passes=-fold-constants` leaves it out).  Addresses
are not folded.
On x86-64 a second row, `address-sink` (`vir/pass/address-sink.cpp`), moves
the address computation of each load and store (`i2p`, `add`, `mul` or `shl`
by a constant, used by nothing else) to right before its access, computed
again for each access of the block that shares it, so the lowering makes one
memory operand, `movl %eax, (%rcx,%rdx,4)`, as clang's -O0 instruction
selection does (`-fvir-passes=-address-sink` leaves it out).  Not at `-O2`,
whose `address-clone` shares an indexed part between accesses on purpose.

Every named local and parameter stays in its frame slot, as with clang: no
promotion to SSA values, no forwarding of a stored value to a later load and
no dead-store removal for those slots (`doc/PLAN-debuginfo.md`).  A
compiler temporary nothing reads loses its stores at every level
(`dead-stores`, `vir/pass/dead-stores.cpp`, required, after `canon`), and a
load of what a store just wrote to a compiler temporary is that value
(`slot-forwarding`, `vir/pass/slot-forwarding.cpp`, required, before it).

### -O1

The frontend and walker also apply local optimizations when `cc_opts.opt >= 1`.

- **Front end**: constant folding across a function body
  (`frontend/c/function-body-fold.c`), library calls known by their arguments
  (`builtin-library-call.c`).
- **Walker** (`codegen/walk/`, `codegen/opt/`): multiplication by constants
  and division by powers of two as shifts (`mulconst.c`, `divpow2.c`), comparisons against zero and known bounds
  (`cmpzero.c`, `cmpbounds.c`), repeated subexpressions (`repeated.c`),
  `~x ^ y` and double unary operators, unused initializers (`unusedinit.c`),
  values a sibling call can pass on (`sibling-values.c`); `switch` as a jump
  table, a bit set or a balanced compare tree (`switch.c`, `switch-values.c`).
- **Inlining**: static and `inline` functions of up to 40 AST nodes.
- **Registers**: the six most used locals of a function (by loop depth, from
  the prepass) live in callee-saved registers.
- **Calls**: sibling calls as tail calls (`-fno-optimize-sibling-calls` turns
  them off; never at `-O0`).  On x86-64 a function whose only calls are tail
  calls without stack arguments aligns no frame for them, and has no epilogue
  behind the last jump when nothing returns (`asm-shape/x64-tail-call-frame.cpp`).  A forwarding wrapper (`return f(args);` alone)
  jumps without a frame.  Any other call in tail position (`return f(...);`, or
  a `void` function's last call; direct or indirect, any arguments and results
  in registers) jumps after the epilogue, when the function takes no address in
  its frame (`&local`, a local array or vector not just indexed, a compound
  literal, inline asm, a VLA or `alloca`, `setjmp`, `__builtin_frame_address`,
  a `try`) -- an address passed to a function whose source drops it before
  returning, inlined or not, does not count (`opt/tail-borrow.cpp`: a static or
  C++ inline function that only loads and stores through it, hands it to such
  functions or `memcpy`'s bytes, or returns it to its caller's own such use;
  the call that is passed it stays a call, since the callee reads the frame) --
  has no live cleanup, and the call has no argument on the stack, no
  result in memory (x86-64), no argument by reference to a copy (arm64).  VIR
  asks the same of its own instructions after inlining and slot promotion: a
  slot's address that only loads, stores and copies use does not count.  A
  record result in two registers is passed on by a jump too, when the
  function returns exactly those, in order.
- **Records** (`arch/a64/codegen/opt.c`, `func.c`): the clean-up passes over
  each function's machine records: liveness, copies, slots, extensions, dead
  records, folds, flags, unreachable code and fall-throughs, a frame only when
  needed, branch relaxation (`src/scripts/record-passes.py` counts what each
  changes).
- **x86-64**: the frame pointer is omitted in leaves (`-fno-omit-frame-pointer`
  keeps it).

### -O2: VIR

Every function goes through VIR (`codegen/vir/build-attempt.cpp`).  A
function VIR cannot build or lower is an error; the reasons are in
`codegen/vir/failure.h`, and `src/scripts/vir-failures.py` counts them over the
suites, a kernel sample, PostgreSQL and SQLite.  `-g` changes no
code: both lowerings write a line-table row at each block and wherever the
source location of VIR's instructions changes (`vir_loc`, SPEC-vir.md 22.7;
vtest dwarf -O 2`, `vtest opt-debug`).

What a function gets, in order (the rows of `codegen/vir/pass-table.cpp`):

1. **The walk**, with inlining per call site: a static function called once
   is inlined up to 4000 AST nodes, other callees up to 150 nodes counting
   what they inline themselves (600 when constant arguments fold them).  A
   call in no loop takes a callee of up to 40 only, unless it is declared
   `inline` or is a C++ template or in-class function. An external
   function of the unit is a candidate too, as in clang, unless it is `weak`
   or `noinline` (`-O1` inlines only `static` and `inline` ones).
2. **The end of the walk** (`pipeline.cpp`): jumps to empty blocks that only
   jump on are threaded, and a walker register read in another block than its
   writer goes through a slot (`variables.cpp`), which `promote` turns into a
   block parameter from `-O1`.
3. **Canonical form** (`canon`): blocks in reverse postorder, unreachable
   ones dropped.
4. **Promotion and slot memory** on VIR, in this order: `slot-copies`
   (`vir/pass/slot-copies.cpp`, from `-O1`, and twice more before the second promotion) makes a
   `memcpy` of one register's bytes into or out of a slot, or of up to four vectors of a type
   the slot is accessed as, or of up to
   64 bytes and sixteen fields (eight when all are of 1 or 2 bytes), each the bytes one access of the slot reads or writes (an object
   copied on has the fields it was stored as), loads and stores, which promotion takes; `promote`
   (`vir/pass/slot-promotion.cpp`) makes frame slots whose address does not escape SSA
   values; `slot-forwarding` (`vir/pass/slot-forwarding.cpp`) makes a load of a slot's
   bytes the value the last store wrote (at `-O2` also 0 for bytes a zero memset still
   holds); `dead-stores` (`vir/pass/dead-stores.cpp`) removes a store none of whose bytes a
   load of its slot reads, when the slot's address does not escape, except volatile stores
   and stores to a pinned slot.  A dump after `canon` still has the stores `dead-stores`
   removes.
5. **Simplification** (`simplify`; `vir/pass/simplify.cpp` with `simplify/rules.cpp`,
   `simplify/value-numbering.cpp`, `simplify/load-forwarding.cpp`, on VIR after `canon`):
   algebraic rules, value numbering over the dominator tree (x86-64: every operation but a
   comparison; arm64: integers within a block; floating point also past calls, as clang, unless
   `-frounding-math` or a `#pragma STDC FENV_ACCESS ON` in the unit marks the function `fenv`; a load's entry is keyed by its
   address, width and sign extension, not its result type: an i32 and an i64 load of the same
   bytes with the same extension find each other, subject to the memory checks), loads forwarded from stores and
   earlier loads, dead stores to slots and dead code removed.  Promotion, the block parameters and
   simplification run a second time
   when simplification freed a slot's address.
   A load through an address that a select chose is the choice of the two values when both are
   known (`chosen_load_rewrite`: `std::min` hands on a reference; floats only as a minimum or maximum).
   A `memcpy` call whose length became a constant of at most 128 bytes, its result unused, is the
   copy itself.
   A compare or a branch that a branch above it decides is a constant (`dominating_comparison`: integers
   and pointers, a branch on a compare with a constant or on the value itself), and a jump that passes a
   constant to a block that only tests it goes to the test's target (`condition-merge`), when what the
   block's parameters are read for lies behind the other target.
   The lanes of vectors have rules of their own (`simplify/lanes.cpp`): a vector rebuilt of its
   own lanes is that vector, a lane of a splat or of an insert is the scalar.
   After it, on VIR, in this order: `join-blocks-inlined` (`vir/pass/join-blocks.cpp`) makes the
   chain of blocks that inlined calls leave one block, in which the passes that follow a slot's
   bytes work; `slot-copies` again; `aggregate-copy`
   (`vir/pass/aggregate-copy.cpp`) copies records no further than needed: a
   temporary filled and copied once is filled at the copy's destination, a
   callee's memory result is written where it is copied to, and a zeroed
   record with a few fields copies as the zero fill and those fields;
   `vector-elements` (`vir/pass/vector-elements.cpp`) builds a vector that a slot's element
   stores have just filled (the set intrinsics) with `vsplat` and `vinsert`, and on x86-64
   `x86-vector-elements` (`arch/x64/vir/vector-elements.cpp`) the 256- and 512-bit ones
   (vsplat, `vpbroadcast`, `vpblendd`; from 16-, 32- and 64-bit stores; at -O0 and -O1 too, as
   `x86-vector-elements-below-o2`, where a set intrinsic's lanes are separate loads: a 32-byte
   load of narrower stores is not forwarded and stalls);
   before them, x86-64, `vector-constants` (`vir/pass/vector-constants.cpp`) makes a vector
   stored or inserted piece by piece from constants (a shuffle table, a literal) one `vconst`,
   loaded whole from read-only data, and again after the second promotion;
   `slot-address-loads` (`vir/pass/slot-address-loads.cpp`) turns a load
   through a choice of slot addresses (a select or block parameter: an
   inlined function returning a reference to an argument) into a choice of
   the loaded values, so that the slots can be promoted;
   `slot-forwarding` again (`slot-forwarding-joined`), for the stores that joining the blocks
   brought to their loads, a stored `p2i` read back as its pointer (the address and length of a
   `std::initializer_list`), and `dead-stores` behind it, which drops the `p2i` that only a dead
   store read, so that the slot whose address it was no longer escapes;
   `overwritten-stores-early` (`vir/pass/overwritten-stores.cpp`) drops a constructor's stores
   and zero fills of a slot that the object assigned over it covers, by a store, a zero fill or a
   copy of a constant length, before `slot-copies` runs again (the slot has one width then),
   and `pair-loads`
   (`vir/pass/pair-loads.cpp`) makes a load of bytes stored in pieces, or inside a wider store, of
   the values stored (two floats are one `unpcklps`, the two halves of an inlined call's
   16-byte result the vector they came from, the halves of a 32- or 64-byte vector `vjoin` and
   `vhalf`, a struct of an int and a bool their bits shifted and or'ed,
   a vector with only its lower half written that half twice, not a load that waits for two
   stores), and
   `slot-halves` (`vir/pass/slot-halves.cpp`) gives 8 bytes that hold two floats one width where
   some accesses are whole and others of one float, also blocks apart (a point passed as an f64
   in a loop that moves it along); then the second promotion
   (`promote-again`, `vir/pass/slot-promotion.cpp`, its rules in `vir/alias.cpp`).  Promotion
   makes 16 bytes that are used as one vector and by its halves or lanes one value too (a
   rectangle computed on two paths and returned as two f64, a vector built from its elements):
   a part written is put in the vector, a part read taken out of it; not where a part is an
   integer of 4 bytes.
   One of two objects chosen by a condition (`c ? a : b`) goes in registers as well: a copy from the
   address chosen is split by the fields of all it may be (`slot-copies`), and a load through it, at
   any constant offset and up to 16 bytes, is a choice between the slots' values
   (`slot-address-loads`), also behind stores that cannot reach those slots (SPEC-vir 6.4: an address
   only chosen and read through exposes no slot).  On x86-64 selects of float and vector registers
   on one condition in a row share a branch, the moves of one side in front of it
   (`x64_vir_vector_select`).
   A `for` or `while` whose body loads something the loop does not change is turned round
   (`rotate-loops`): the test once in front of it and then at its end, so that the load may leave
   it (`hoist-loop-loads`); the body may not run at all, so before that it could not.  A sum
   kept in memory (`for (...) *p += a[i];`) is carried in a register and still stored each round
   (`loop-carried-loads`): the load waited for the store of the round before.  On x86-64 a sum
   that a loop carries is an addition's first operand, whose register the result takes.
   A loop that walks arrays by an int up to a count from outside (`i < n`) counts bytes instead:
   one 64-bit offset that every access adds to its base, compared with `n * size` made in front
   (`induction-offsets`), where the index does not overflow and the offset takes its place, or the
   size is none that an address multiplies by.  `hoist-loop-loads-early` runs before it, for a
   bound that is loaded (`i < s->n`).
   What a loop computes from values it does not change (`x / y`, `x * y + 3`, a vector of one value)
   is computed once in front of it (`hoist-loop-values`), also where a round might not have reached it:
   overflow that is undefined in the loop is then defined, unless every round computes it.  An
   integer division, which can trap, stays.  When the values that live through the loop would be
   more than the registers only float divisions and square roots go; a compare, a displacement and
   an address's scale are never worth a register.
   A number that only goes between memory and vectors is loaded and stored as a float
   (`vector-scalars`), and on x86-64 two computed doubles stored side by side are one vector
   (`pair-stores`), as the lanes of one vector are on both targets.
   What a loop does not change of an index is added to the base in front of it (`loop-bases`), so that
   the counter alone is left; read with several scales that addresses have, it is one 64-bit counter.
   `simplify` makes a choice written with a mask, `(t & m) | (e & ~m)`, one `vbitsel` (the mask's
   complement and three operations otherwise), and an `and` where one side is zero, at every
   vector width (`vir/pass/simplify/lanes.cpp`, `mask_choice_simplify`).
   On x86-64 `x86-operators` makes such a choice between the two values a strict float compare
   compared `minps`, `maxps`, `minpd` or `maxpd`, which give the second operand where the two are
   equal or unordered, as the choice does; `<=` stays a compare.
   On x86-64 both halves of a 128-bit product come from one `mul` (`wide-products`: a `mul` and a
   `umulhi` of the same values in one block), not from an `imul` and a `mul`.
   Between the two integers a compare is of, signed or unsigned, it is `pmin` or `pmax`, however the
   compare is made (the signs turned over, or the maximum compared with one of the two).
   An x86-64 conversion to a float, or a scalar `sqrtss`, writes only the low lane and so waits for
   its register's old value: from `-O1`, not at `-Oz`, the lowering zeroes the register first
   (`x64_vir_float_wait_break`), and an unsigned conversion of 8 or 16 bits is the signed one.
   On x86-64 `lane-moves` (`vir/pass/lane-moves.cpp`), in front of `pair-loads` and again after
   `join-blocks`, follows each byte of a private slot back to the vector it is from: a vector
   put together of the lanes of one or two others is one shuffle (`vshuffle`), not a store of
   each lane and a load that waits for them all.  Four numbers read side by side from memory, in
   any order and with no write between, are one load and a shuffle; any four floats are joined two
   by two; a scalar stored over one lane of a stored vector is inserted.
   `lane-division` (`vir/pass/lane-division.cpp`, from `-O1`, behind `x86-operators`) divides
   unsigned 16-bit lanes by one constant with `pmulhuw` and a shift, also a constant that only
   inlining shows (`(x + 127) / 255` of a vector class); by anything else, lane by lane.
   `math-calls` (`vir/pass/math-calls.cpp`, every level) computes the C library's `sqrt`,
   `fmin`, `fmax`, `fabs` and their `f` forms in place, for C and C++ alike: `sqrt` by its
   instruction, with the call kept on a cold path for an argument that may set `errno` (none with
   `-fno-math-errno`; at `-O0` the call alone).  Not with `-fno-builtin`, a function defined in the
   unit, or `-mgeneral-regs-only`.
   `merge-stores` (`vir/pass/merge-stores.cpp`, from `-O1`) makes one store of constants stored
   side by side, or of one value stored again and again (`v & 255` times `0x01010101`, then a
   splat), up to 16 bytes, two 64-bit ones where a loop stores a value from in front of it;
   `merge-slot-stores` is the same for private slots alone and earlier,
   where a copy of 8 or 16 bytes out of or into such a slot also becomes a load and a store, so
   that `promote-again` takes the slot.  Not past an access of the same bytes or a call, not
   narrower than a slot's loads can follow, no vector with `-mno-sse`/`-mgeneral-regs-only`, none
   wider than the claimed alignment with `-mstrict-align`.
   Late, after `join-blocks`, `pair-stores` (`vir/pass/pair-stores.cpp`) makes the two lanes of a
   vector stored side by side the vector's store.
   From `-O1`, `delete-loops` (`vir/pass/delete-loops.cpp`) first removes a loop that has
   no effect and ends: its back edge is marked `finite` (C11 and later and C++ let a loop whose
   condition is not constant be taken to end, as clang; `-f[no-]finite-loops`), or a counter
   provably reaches a value from outside.  A value read after the loop is computed first
   only when the loop counts in steps of one to its bound and the value grows by the same
   amount each round.
   Before `simplify`, `unroll` (`vir/pass/unroll.cpp`, on VIR after `canon`) unrolls in full a straight-line
   loop without calls whose counter, step and bound are constants, up to 16
   iterations and 640 instructions; one that tests at its end (`do ... while`) too, also when
   what it compares is two values a constant apart that move by constants (`p != end` with
   `end = p + 64`, whatever `p` is: Skia's pipeline stages, whose loops run once);
   with `-fvectorize`, a loop of scalars only up to 8, longer ones being the
   vectorizer's.  Then `unroll-branches` (`vir/pass/unroll-branches.cpp`)
   unrolls in full a loop that branches or calls inside when a test of a
   counter with a constant start and step, on every round's path, bounds it to
   at most 8 rounds and 480 instructions (a LEB128 decoder's byte loop); the
   values read after it go through slots that `promote-again` makes values
   again.
   **Switches that choose values** (`vir/pass/switch-values.cpp`, on VIR, before condition merge): when
   every case leads to one block with other arguments, or returns a value, the switch is a range check
   and the arguments are computed: one value, two values and a compare, a product, a field of a packed
   constant, or a bit that selects.  Constants that no register holds stay a jump table.
6. **Condition merge** (`vir/pass/condition-merge.cpp`, on VIR): `a && b` and `a || b` whose
   result is a value become one compare chain (arm64: `ccmp`).
7. **If-conversion** (`vir/pass/if-conversion.cpp`, on VIR): diamonds and triangles with small
   arms become selects (`csel`, `cmov`).
8b. **x86-64's operator rules** (`x86-operators`, `arch/x64/vir/operators.cpp`, a VIR pass of
   the x86-64 target's own, after `join-blocks`): the elementwise max and min as `pmaxsw` and
   `pminsw`, `x + (y - z)` on integer lanes as `(x + y) - z` with z's load behind the sum (each
   load a memory operand), `pand` with all ones dropped, a shift by a constant vector count
   by an immediate, and with AVX-512 a blend by the mask of
   a compare's lanes as a choice by their bits (`vbitsel`, one `vpternlogd`; the lanes
   may be tested by their sign alone, `vpmovd2m`'s bits), a broadcast of a constant as
   a constant vector.
8a1. **Cold blocks** (`cold-blocks`, `vir/pass/cold-blocks.cpp`, on VIR, from `-O1`, the last row): a
   block from which every path traps, a landing pad, and what only those reach are marked `cold`;
   the layout (`vir/layout.cpp`) puts them behind the others, x86-64 after the return.  A call of a
   function that does not return ends its block with a trap (both C++ analyses and C), so nothing
   is kept in registers for the code behind it.
   Condition merge (6) also threads a jump through blocks that only hand values on, the returns of
   functions inlined into each other, up to 32 of them; a block that computes or whose value is read
   behind the test stays.  `pair-loads` makes a 2-byte load of two stored bytes from the bytes.
   The simplifier puts a compare's constant on the right, folds unsigned compares with 0, and takes
   the answer of the same compare from a branch above.  x86-64 returns where the block ends when
   there is nothing to restore, and makes a float equality that is a value from `cmpss`'s mask (a
   select of integers reads the flags with two conditional moves).
8a3. **Constant division** (`constant-division`, `vir/pass/constant-division.cpp`, on VIR, from `-O1`,
   in front of the vectorizer): an integer division or remainder by a constant is a product
   (`include/vir/integer-division.h` has the numbers).  The difference of two pointers is an exact
   division (`sdiv exact`, `ashr exact`; [expr.add]/5), one shift and one product, and the simplifier
   knows more of it: times its divisor it is the bytes, two of them compare as their bytes, and a
   division by a constant that nothing reads goes (`std::vector`'s `size()`, moves and asserts).
8a2. **Stepped counters** (`step-compare`, `vir/pass/step-compare.cpp`, on VIR, from `-O1`): a
   compare of a counter with a constant, or a branch on it, beside the counter's step and its
   last use, asks the stepped value: `n-- > 0` is `n1 >= 0`, `n--` is `n1 != -1`.  An order needs
   a step that does not wrap.  x86-64 reads the flags an addition or subtraction leaves for a
   compare of its result with zero, and the borrow for one with -1
   (`x64_vir_flags_are_of_result`).
8b2. **Float extremes** (`float-extremes`, `vir/pass/float-extremes.cpp`, on VIR, x86-64, every
   level): the select between two floats by a strict compare of the two is `fmin` or `fmax`,
   minss and maxss, which give the second operand where the two are equal or unordered.  One
   operation reads each value once, so that load sinking leaves the second in memory.
8c. **Load sinking** (`load-sink`, `vir/pass/load-sink.cpp`, on VIR, x86-64, after the passes
   that move addresses): a load that one instruction reads moves to right in front of it, with
   the address and the broadcast between that only it needs, past nothing that may write its
   bytes.  A vector loaded in one type and read in another is loaded in that.  The lowering then
   makes it the reader's memory operand: a scalar float's, a 256- or 512-bit vector's, one of 16
   bytes that is aligned (a constant vector is), any of a fused multiply-add's three, and with AVX-512 a broadcast load
   or a constant vector as `{1to16}` (`arch/x64/vir/folds.cpp`).  Integer
   arithmetic and compares have one of their own width.
8. **Address cloning** (`vir/pass/address-clone.cpp`, on VIR, x86-64): a pointer plus a
   constant that several loads and stores use is added again in front of each,
   so that every one folds it as its displacement instead of sharing an `lea`.
9. **Carry placement** (`vir/pass/carry-placement.cpp`, on VIR): the compare that asks whether
   an unsigned addition wrapped (`s < x` after `s = x + y`) or an unsigned
   subtraction borrowed (`x < y` beside `x - y`) moves to right behind it, and
   the lowerings read it from that instruction's flags (`adds`/`subs` and a
   condition on arm64, `add`/`sub` and `setb`, `jb` or `cmovb` on x86-64)
   instead of comparing again.  A multi-word addition written in C and the C
   bodies of `__builtin_addc`/`__builtin_subc` are the shape.
   On VIR after carry placement, in this order: **hoist-loop-loads** and **increment-sink**
   (`vir/pass/`, both below): loads the loop never writes moved in front of it, and an addition
   of a constant moved behind its base's last use in the block.  Then, once, `shift-counts`
   (`codegen/vir/shift-counts.cpp`, a row of the builder's table after `increment-sink` and
   before `compact` and `redundant-extensions`): a shift reads its count from in front of an
   extension or truncation, which the simplifier's rules make; its dump is the first that
   shows the narrowed counts.
9a. **Demanded bytes** (`demanded-bytes`, `vir/pass/demanded-bytes.cpp`, on VIR, from `-O1`, behind
   `redundant-extensions`): an extension or a mask that changes only bytes nobody reads is its
   operand.  The bytes read are followed backwards from narrow stores, returns, arguments and
   truncations through `+ - * & | ^ ~ <<`, right shifts by a constant, `select` and the arguments of jumps;
   what loses its operands' extensions loses `nsw`/`nuw`.  On x86-64 System V a narrow
   parameter comes extended (`param ... byte`), as clang's callees assume of their callers.  Not
   done: a variable shift's range, bits instead of bytes, `bswap`.
10. **Register allocation** (`vir/alloc.c`, `SPEC-vir.md` 15): greedy, in block
   order, on SSA, with parallel moves on edges; callee-saved registers chosen
   per function.
11. **Lowering** (`arch/a64/vir/`, `arch/x64/vir/`): block layout with loop
    rotation (the test at the bottom of a loop) and duplication of a loop's
    entry test; shrink-wrapping (the prologue only on the paths
    that need a frame, from `-O1`; arm64: not with `-fasynchronous-unwind-tables` on ELF).
12. **Records**: the same clean-up passes as `-O1`.

### The vectorizer (`-O2` and up)

- **The loop vectorizer** (`vir/pass/vectorize.cpp`, on VIR, `RESEARCH-vectors.md`):
  innermost loops of straight-line bodies with 4- and 8-byte elements at
  constant strides become 128-bit vector loops in front of the scalar loop,
  which runs the rest (NEON on arm64, SSE2 on x86-64); inductions, integer
  sums, counted comparisons (`n += a[i] < b`) and ordered floating-point
  reductions (no reassociation); shifts by a constant, `int` from `float`, and
  the smaller or larger of two floats have lane forms.  A loop whose
  accesses it cannot prove separate stays scalar; so does a loop that is only
  a search (a maximum and its index), and one whose elements at a stride cost more to put
  together and take apart than its lanes save (two fields of a record filled with one value).  Loops over 1- and
  2-byte elements become eight lanes (`i16x8`) when the stored values need only
  add, subtract, multiply, and, or and xor, at unit strides; a right shift by a
  constant too where the value shifted down is known to fit 16 bits (`a * b + 128`
  of two bytes).  An index `off + i` of 32-bit
  unsigned values counts as linear, behind a run-time test that it does not
  wrap in the vector iterations.
- **Loop constants** (`codegen/vir/loop-constants.c`): in an innermost loop
  without calls, up to six constants that cost instructions each round (a
  symbol's address, a floating-point constant, a compare's bound that is not
  an immediate) are made once in front of the loop.

Neither runs under `-mgeneral-regs-only` (the kernel's flag).

## Options for one optimization

Each row of `CC_OPTIMIZATIONS` is `-fNAME` and `-fno-NAME`, on from its level
up.  An option overrides the level whatever their order.  The VIR clean-up passes run from `-O1`, the rest from `-O2`.

| Option | From | What it does |
|---|---|---|
| `-frotate-loops` | `-O1` | a loop's test at its bottom: in VIR when a load can then leave the loop (`rotate-loops`), else in the lowering's block order |
| `-fshrink-wrap` | `-O1` | the prologue moves to the paths that need a frame (arm64: not with unwind tables; x86-64: a frame without rbp) |
| `-fvectorize` (`-ftree-vectorize`) | `-O2` | the loop vectorizer |
| `-fhoist-loop-constants` | `-O1` | (`vir/pass/hoist-loop-constants.cpp` for loops the vectorizer leaves, the vectorizer's own for the loops it makes) an innermost loop's constants made once in front of it: symbol addresses, float constants, compare bounds that are no immediate, vector splats of a constant (in a loop without calls) |
| `-faddress-clone` | `-O1` | x86-64: a pointer plus a constant that several accesses use is added again at each (`-fno-address-clone` keeps one shared `lea`) |
| `-fsink-increments` | `-O1` | VIR: an `add`, `sub` or `ptradd` of a constant moves behind its base's last use in the block (`vir/pass/increment-sink.cpp`), and behind the integer compare of a load that it would stand between, so the old and the new value are not both live (zlib's `*out++ = *from++`) and the compare reads its second load from memory; never past a reader of the sum |
| `-fhoist-loop-addresses` | `-O1` | VIR: in an innermost loop without calls, a pointer addition of a base and a non-constant index that the loop does not change (with the extensions and scalings that make them) is made once in front of the loop (`vir/pass/hoist-loop-addresses.cpp`), at most four to a loop: Stanford/Puzzle's `p[i][j]` row address |
| `-fhoist-loop-loads` | `-O1` | VIR: a load in a natural loop with one preheader, in a block that dominates every back edge and exit, whose address is constant offsets from a value defined outside and that no store of the loop may write moves in front of the loop with its address additions (`vir/pass/hoist-loop-loads.cpp`).  No call, atomic, barrier, asm, `memcpy` or `memset` in the loop; only a store to the same base value at a disjoint offset or with another nonzero alias tag (`-fstrict-aliasing`, SPEC-vir.md 7.2) passes, a store through another pointer stops it |
| `-funroll-loops` | `-O2`, not `-Os` or `-Oz` | VIR: a small loop whose number of rounds is known when it starts runs 2, 4 or 8 of them at a time, the most that stay within 28 instructions, and then the rest one by one (`vir/pass/unroll-counted.cpp`). The rest of a vectorized loop (`short` on its header) stays as it is |
| `-fhoist-loop-values` | `-O1` | VIR: pure arithmetic that a loop repeats on values it does not change is made once in front of it (`vir/pass/hoist-loop-values.cpp`), innermost loops first; twice, the second time behind the loads that left the loop |
| `-fcarry-flags` | `-O1` | an unsigned carry or borrow test reads the flags of its addition or subtraction (`-fno-carry-flags` compares again) |
| `-fredundant-extensions` | `-O1` | VIR: an `ext` of the same type or an `and` with a mask whose operand already fits, by known bits through block parameters and loops, is its operand (`vir/pass/redundant-extensions.cpp`) |
| `-fstrict-aliasing` | `-O1` | type-based aliasing, as clang's default: a load or store carries an alias class from its C type (signed and unsigned share one, an enum is its underlying type, all pointers are one), and a store of one class does not write what a load of another reads (the tag of VIR's `load` and `store`, SPEC-vir.md 7.2, `vir::may_alias`): the simplifier's load forwarding keeps a load across it (vir/pass/simplify/load-forwarding.cpp) and `-fhoist-loop-loads` moves a load past it.  Character types, records, unions, vectors, atomics, copies and `memcpy` alias everything, as does any access through a union member.  A TU with a `may_alias` attribute, and C++, has none yet (the type does not keep the attribute) |

With a C++ prefix (`-fcxx-prefix=`) the prefix's declarations get symbols,
and its inline functions code, only when the file uses them;
`-fno-cxx-prefix-lazy` turns that off.  `-fcxx-prefix-early` instantiates
every template the prefix uses at its end; a translation unit that declares
what those instantiations should have seen fails, so the caller must compile it
without the prefix (vbuild does).

Besides these, the options clang has: `-fno-jump-tables`,
`-fno-optimize-sibling-calls`, `-fomit-frame-pointer`.

## Developer options for VIR

`-fvir-*` options are aids for testing and measuring VIR.  They are accepted
by v++ and vcc alike.  They work at every level.

| Option | What it does |
|---|---|
| `-fvir-verify` | the verifier runs on every function built; a rejected one is an error, the verifier's messages on stderr |
| `-fvir-dump` | each function's VIR on stderr |
| `-fvir-dump-after=PASS[@F]` | after row PASS (`canon` or a later VIR pass), each function (or F) on stderr as a unit of its own that `virtest` reads (`vtest vir-roundtrip` splits and checks them); `all`: after each row that ran, which `virtest --equiv-dump` compares row by row (`vtest vir-equiv`) |
| `-fvir-report` | a line per function on stderr: `vir: F: lowered, N spills`, or why not |
| `-fno-vir-check` | without the allocation checker, which runs on every function at every level (`-fvir-check`, the default); a failure is an internal error (status 70) naming the function |
| `-fvir-stats` | per TU on stderr: functions through VIR and why the others failed (`src/scripts/vir-failures.py`) |
| `-fvir-passes=ITEMS` | leave out (`-NAME`), select (`only=A+B`), add (`+NAME`), check (`verify`, `verify=A+B`, `analyses`) or time (`time`, printed with `-fvir-stats`) the builder's passes (at `-O1` only its required rows and those marked FromO1 run, whatever the items); `codegen/vir/pass-table.cpp` |
| `-fvir-bisect-limit=N`, `-f[no-]vir-bisect-print`, `-fvir-bisect-function=NAME` | clang's `-opt-bisect-limit` for wrong code: a pass that offers items (slot promotion: each slot) transforms only the first N of a function, `-fvir-bisect-print` names each (`BISECT: running #k pass=P ...`), `-fvir-bisect-function` limits the count to one function; binary search N for the first bad item |
| `-fvir-vectorize-report` | a line per innermost loop the vectorizer looked at: vectorized, or why not |
| `-fvir-ccmp=select\|all\|none` | which compare pairs the condition merge joins: where if-conversion follows (default), every pair, none |
| `-fvir-probe=MASK` | a `nop` after each allocator edit of the kinds in MASK (bits 0-7 on both targets; x86-64 adds 8 definition store, 9 lowering, 10 edge exchange), to count them by instructions retired (`arch/a64/vir/moves.c`, `arch/x64/vir/moves.c`) |
| `-fvir-map` | x86-64: each allocator edit between `# vl-site` and `# vl-end` comments in the assembly, and the allocator's decisions (`vl-function`, `vl-entry`, `vl-slot`) on stderr (`src/scripts/sqlite/vir-edits.py`) |
| `-fvir-map-function=NAME` | x86-64: `-fvir-map` and `-fvir-probe` in function NAME alone; never changes another function's code |

The harnesses take the level as an option: `src/scripts/vcc-ctests.py -O1|-O2|-O3`
(vcc's level; clang's reference stays at `-O2`) and `--vflags` for vcc-only
flags, `src/scripts/vir-failures.py --level`, `src/scripts/sched-measure.py emit -O`.
The code-shape checks of `vtest asm-contracts` were written for the
direct emitter and are off (it compiles and runs every level); VIR's gaps
against their rules are in TODO.md.

## Measurements (2026-11-13, M1 Pro, shared machine under load)

| | `-O0` | `-O1` | `-O2` | `-O3` |
|---|---|---|---|---|
| C suites, `vcc-ctests.py` (2129 tests) | | 2129 pass | 2129 pass | 2129 pass |
| TSVC_2 checksums (151) | | 151 | 151 | 151 |
| TSVC_2, G cycles (clang -O3: 4.77) | | 23.76 | 9.30 | 6.35 |
| sqlite3.c `-c`, wall, 1 thread | 0.17 s | 0.21 s | 0.68 s | 0.70 s |
| sqlite3.c `__text` bytes | 1 216 396 | 933 500 | 1 252 108 | 1 253 268 |

`-O2` code is larger than `-O1`'s because of the inliner.  Compile cost of
the switch, `src/scripts/vbench.py gate` against the commit before it (the kernel
corpus, `-c -O2`, one thread, instructions retired): the front end and the
assembler unchanged, code generation +90 % (708 to 1348 M instructions),
the whole compile +9.5 % (+18 % cycles).  PLAN-vir.md's V7 proposes at most
+15 % for `-O2` compilation in total.  The arm64 kernel
(`src/scripts/vccd-kbuild.sh`, `-O2`, now through VIR) builds in 17.1 s at `-j 6`
on the loaded machine and boots Debian (`src/scripts/boot-test.py`); VIR lowers
about half of its functions (inline assembly is most of the rest).
