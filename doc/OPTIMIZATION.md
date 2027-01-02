# Optimization levels

vcc has one code generator, **VIR** (`SPEC-vir.md`).  C, C++ and Rust
each build it through one library, `codegen/gen/`.  From there all take the
same way: the pass table (`codegen/vir/pass-table.cpp`), register allocation
(checked on every compile), the target's lowering to machine records, and the
clean-ups on those records.  A function VIR cannot compile is an error naming
the function and the reason (`vcc_cannot_compile_function`; the reasons are
`codegen/vir/failure.h`).  No environment variable selects an optimization.

The levels are resolved by the library (`src/vroom/generator-options.cpp`) into
`cc_opts.opt` (0-3) and `cc_opts.optimize`.  The options a level turns on are
one table, in `src/vroom/codegen-options.cpp`; the code generator reads them as
`cc::Optimizations` (`src/include/frontend/cplusplus/c/cc.h`).

## The levels

| Option | Level | Code generator | `__OPTIMIZE__` |
|---|---|---|---|
| `-O0` (default) | 0 | VIR with required construction passes | no |
| `-O1`, `-Og`, `-O` | 1 | nearly every pass: slot promotion, the simplifier, full unrolling, if-conversion, loop hoisting, address and increment rows | yes |
| `-O2`, `-Os` | 2 | `-O1`'s passes, and `aggregate-copy`, `vector-elements`, `x86-vector-elements`, `vectorize`, `unroll-two`; wider inlining | yes |
| `-Oz` | 2 | as `-O2` without the loop vectorizer (`-fvectorize` turns it on) | yes |
| `-O3`, `-O4` and up, `-Ofast` | 3 | as `-O2` (clang and GCC 12+ vectorize at `-O2` too) | yes |

`-Os` and `-Oz` also define `__OPTIMIZE_SIZE__`.  Two choices are
size-specific, both clang's and both at `-Oz`: no loop vectorizer unless `-fvectorize` is given
(`src/test/asm-shape/x64-vectorize-oz.c`), and on x86-64 no `xorps` before a conversion to a float
or a square root, which keeps it from waiting for its register's old value from `-O1` on
(`x64_vir_float_wait_break`).  Otherwise their code is `-O2`'s.  `-Ofast` sets the level only: as with
clang, `-ffast-math` is its own option.  The last `-O` on the command line wins.

### -O0

VIR runs the passes required to construct and lower SSA. The optional
SSA clean-up passes (`VirbuildPassFlagFromO1` in `codegen/vir/pass-table.cpp`) start at `-O1`, as
clang's and GCC's do.  At `-O0` and `-O1` one more row,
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

On x86-64 an integer load whose one reader is an add, sub, and, or, xor, imul
or compare of its width is that reader's memory operand, at every level
(`arch/x64/codegen/copies.cpp`, on the records): `subl (%rsi), %edi`.  So is a
spilled value's reload, where its register is written again before anything
else reads it.
  A load moved to an `xmm` register, and an `xmm` register moved to be stored, need
no general register (`movss (%rsi), %xmm0`).

### -O1

Most passes start here ("The passes" below).  Besides them:

- **Front end** (C): constant folding across a function body
  (`frontend/cplusplus/c/function-body-fold.cpp`), library calls known by their arguments.
- **Variables that do not change**: a `static` scalar that nothing in the unit writes, and a `const`
  one defined with an initializer, are their initial value (`codegen/unwritten-statics.cpp`).
- **Inlining**, see `-O2`.
- **Returns** (x86-64, `-O2`, not for size): a return on the usual way takes the frame back itself where that is `pop`s
  alone; the seldom ones, a realigned frame and one with `rbp` or a stack guard jump to one epilogue
  (`asm-shape/x64-returns-in-place.c`).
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
- **Records** (`arch/a64/codegen/opt.cpp`, `codegen/rec/`): the clean-up passes over
  each function's machine records: liveness, copies, slots, extensions, dead
  records, folds, flags, unreachable code and fall-throughs, a frame only when
  needed, branch relaxation.
- **arm64**: loads and stores side by side are one `ldp` or `stp` once the frame is laid out
  (`arch/a64/codegen/pairs.cpp`), also with others between them that leave the registers and the
  memory alone; volatile ones never.  A copy of 16 to 128 bytes goes through q registers, 32
  bytes at a time, but with `-mgeneral-regs-only` and `-mstrict-align`.
- **x86-64**: the frame pointer is omitted in leaves (`-fno-omit-frame-pointer`
  keeps it).
- **x86-64**: a function that reads `__builtin_frame_address(0)` only to compare it, or to make a
  number of 32 bits of it, needs no frame pointer: the address is computed from `%rsp`.  One that
  stores it, returns it or passes it on keeps `%rbp`, which may be followed to the caller.

### Inlining

- **C and C++**, on VIR (`vir/inline.cpp`, limits in `codegen/vir/build-attempt.cpp`), from `-O1`.  C's functions are made as VIR
  before any code is (`codegen_functions_save`).  What `__builtin_constant_p`, `__builtin_object_size` and an
  asm's `i` operand ask of a parameter is answered behind the inliner (the row `constant-questions`), and a call of a
  function declared with `error` is reported where it is left (`late-errors`).
  Functions that call each other in a circle are never inlined (`vir/recursion-groups.cpp`).
  A function of up to 60 instructions that calls itself is copied into itself from `-O2`, three copies deep and up
  to 300 instructions in all, where those calls are a tenth of its time or more (`virbuild_inline_into_itself`): as
  GCC, which LLVM does not do.
  Each function is optimized before those that call it
  (`virbuild_functions_reduce`), and they inline what is left of it, as with LLVM.
  A callee too large as the front end built it is weighed as optimized
  (`vir::inline_optimized_cost`), as the constants of the call leave it: 45 instructions (`-O3`: 50, and 105
  in a loop of a loop or where the call takes 15% of the time that caller and callee take together, estimated by
  `vir::expected_time`: a wrapper's call, as gcc's `inline-min-speedup`), 65 for one written `inline` (not
  for a member function defined in its class, a `constexpr` one or a template's
  instance that are not), 9 where the call is cold: in a block marked so, or
  one that runs on fewer than every fiftieth call of the caller by
  `vir/block-frequency.cpp`'s estimate, as an arm of a large switch.  What an
  `always_inline` function calls is decided in each function that takes it in.  A call
  costs 5 and its arguments, and what the copy saves is taken off: the call, its
  arguments, and the loads and stores of the caller's variables whose addresses it
  passes.
  A static function called once is taken in whatever its size, but not at a cold call
  of a caller that may be inlined itself (a cost of 200 at most).
  A caller stops growing at 40,000 instructions, but for `always_inline` functions, such only calls, whose
  copy takes the function's place, and, up to four times that, functions of 32 at most.
  A function that calls itself takes copies with 1024 bytes of objects together at
  most, for its frame is there once a level (LLVM's
  `recursive-inline-max-stacksize`).
- **The frame** (`vir/slot-colouring.cpp`): variables that are never in use together share storage,
  also those whose addresses escape: of two cases of a dispatcher, whatever each inlines, one runs.

### The passes

The rows of `codegen/vir/pass-table.cpp`, in the order they run.  Unless the
place says otherwise a row is the pass of that name in `vir/pass/`.  "From" is
the first level that runs it.  A row marked (*) runs only if a pass since the
last unmarked one changed the function.  The manual has a page for each pass, with an
example before and after it ([Optimization passes](manual/passes.md)).

| Row | From | What it does |
|---|---|---|
| `canon` | `-O0` | canonical form: blocks in reverse postorder, unreachable ones dropped (`vir/vir.cpp`) |
| `x86-population` | `-O0`, required | x86-64 without POPCNT: a count of one bits is the sums of its bit fields; behind the inliner, so a header's helper uses the instruction where its caller has it (`arch/x64/vir/population.cpp`) |
| `arm64-asm` | `-O1` | arm64: an `asm` statement that is one instruction on vector registers, as most intrinsics of `<arm_neon.h>` are, is `neon` or `neoninto`: the passes move, number and copy it, and its operands stay in their registers. Behind the inliner, as an intrinsic is a function (`arch/a64/vir/assembly-instructions.cpp`) |
| `tail-recursion` | `-O1` | a self call in tail position is a loop, also with up to four operations on its result that come to one (`f(x) + 1 + f(y)`) (today also with `-fno-optimize-sibling-calls`: #1871) |
| `default-cases` | `-O1` | a case of a `switch` that does what the default does for its number is the default's: a `memcpy` for each size and one for the others is one |
| `memory-calls`, `memory-calls-again`, `memory-calls-answered`* | `-O1` | `memcpy` of up to 128 bytes, `memmove` and `memset` of up to 32 (zeros: 256) in place; the checked forms that `_FORTIFY_SOURCE` calls lose a check that cannot fail |
| `promote`, `trivial-promoted`* | `-O1` | frame slots whose address does not escape become SSA values (`slot-promotion.cpp`), bytes that are written in one width and read in another among them: joined where they are written in parts, taken apart where they are written whole; a copy into or out of a slot, of up to 64 bytes and sixteen fields, is a load and a store of each field first, and a constant stored into part of one (an empty `std::optional`'s byte) does not split it; block parameters with one value go |
| `math-calls` | `-O0` | `sqrt`, `fmin`, `fmax`, `fabs` of the C library in place (arm64: `fminnm`, `fmaxnm`, and `floor`, `ceil`, `trunc`, `round`, `rint` and their like as `frint`); `sqrt` keeps the call on a cold path for `errno` (`-fno-math-errno`: none; `-O0`: the call alone) |
| `slot-forwarding` | `-O0` | a load of a slot is the value last stored there; from `-O1` a copy of up to 64 bytes out of a slot whose bytes are all known is up to eight stores |
| `slots-around-calls` | `-O1`, not for size | a variable of up to 64 bytes whose address only seldom made calls have, of functions that are seen not to keep it (`kept-addresses.cpp`), is a slot of its own between them, which `promote` makes values: a `std::vector` and the element that is pushed on it |
| `dead-stores` | `-O0` | stores to slots nothing reads go; never a volatile store or a pinned slot |
| `fold-constants` | `-O0`, `-O1` only | the simplifier's rules on instructions with constant operands, and a select a constant decides |
| `address-sink` | `-O0`, `-O1` only | x86-64: an access's address computed right before it |
| `unused-allocations`, `unused-allocations-again` | `-O1` | memory from `malloc`, `calloc`, a new-expression or `__builtin_operator_new` that is only written, tested for null and freed is not allocated, and the loop that filled it in goes |
| `constant-questions` | `-O0`, required | `isconst` and `objsize` that no pass answered are 0, and -1 or 0; the sizes of allocations and of block parameters are found here.  Not of a function that is optimized to be inlined: its caller may know |
| `simplify-answered`*, `promote-answered`* | `-O1` | the ways that those answers close go, and what was in memory for them |
| `dead-branches` | `-O1` | a branch whose two ways do nothing and meet again with the same values is a jump |
| `fill-loops` | `-O1` | a loop that stores one repeated byte to consecutive addresses is a call of `memset`, one that copies elements to an object of its own a call of `memcpy` (not with `-ffreestanding`, `-fno-builtin`) |
| `delete-loops`, `delete-loops-again`, `simplify-emptied` | `-O1` | a loop without effect that ends (`-f[no-]finite-loops`, or a counter that provably ends) goes; one that only adds the same number each round, also in a sum of 8 or 16 bits, is a product; a pointer that runs to `p != end` is `end` behind it |
| `unroll`, `unroll-branches`, `simplify-peeled`* | `-O1` | full unrolling: straight-line loops, counted by a number or by a pointer against its end, of up to 16 rounds and 640 instructions (8 rounds for scalar loops the vectorizer may take); loops with branches or calls of up to 8 rounds and 480 instructions |
| `loop-entry-fold` | `-O1` | a loop's test known on entry |
| `simplify` | `-O1` | algebraic rules, value numbering over the dominator tree, loads forwarded from stores and earlier loads (`simplify/`).  A store of what was just loaded from the same bytes goes, a small number shifted out is 0, `x & ~x` is 0 and `x \| ~x` all ones, `c ? ext x : ext y` is one extension of the choice, `x + 1 > y` is `x >= y`, `x % 8 == 0` of a signed `x` tests the low bits, and on x86-64 `x < y ? -1 : x > y` is `(x > y) - (x < y)`.  An unread call of a `pure` or `const` function goes, and of a C library function that only reads (`strlen`, `memcmp`).  A bit-field read is one shift or mask instead of two shifts, and one written whole with a constant loses the mask of its old value.  Behind a branch, what it decided is a constant: compares, and the 0 or 1 of a compare that is passed on.  Behind `n > 3`, `n - 3 > n` is false (the check in `string_view::substr`); a compare of a block parameter is decided when all the constants passed for it answer alike; a `bool` read from memory is 0 or 1 (`bits 1`, `SPEC-vir.md` 7.2), as with clang's `-fstrict-bool`.  x86-64 numbers every operation but a comparison across blocks, arm64 integers within one; floating point past calls too unless the function is `fenv` (`-frounding-math`, `FENV_ACCESS ON`) |
| `scaled-tests` | `-O1` | a loop's test of a multiple of its counter (`4 * k < 128`) is of the counter, which the loop passes read |
| `tested-values` | `-O1` | a number is the constant that a branch on the way found it equal to, and a `switch` has no case for one it was found unequal to |
| `unroll-branches-again`, `simplify-branches`* | `-O1` | the same again on what `simplify` made constant |
| `join-blocks-inlined`, `promote-simplified` | `-O1` | the block chains of inlined calls joined, then promotion of the slots whose addresses the simplifier found |
| `aggregate-copy` | `-O2` | records copied no further than needed |
| `vector-constants` | `-O1` | x86-64, arm64, WebAssembly with simd128: a vector filled piece by piece from constants is loaded whole from read-only data (arm64: made by `movi`, `mvni`, `fmov` or through `x16`) |
| `vector-elements`, `x86-vector-elements` | `-O2` | a vector built from the element stores that filled its slot; the 256- and 512-bit ones on x86-64 (`arch/x64/vir/vector-elements.cpp`; at `-O0` and `-O1` as `x86-vector-elements-below-o2`) |
| `slot-address-loads` | `-O1` | a load through a choice of slot addresses, one of them perhaps a field outside the frame, is a choice of loaded values, so that the slots promote |
| `overwritten-stores-early` | `-O1` | a store to a slot that the next one overwrites goes, on the joined blocks |
| `merge-slot-stores` | `-O1` | a private slot filled in pieces and read whole is filled at once; `promote-again` divides the copies of what fills it |
| `lane-moves` | `-O1` | x86-64, arm64, WebAssembly with simd128: a vector put together of the lanes of one or two others is a shuffle, not stores and a load that waits for them; one of the same scalar in every lane is its splat |
| `inline-found` | `-O1` | a call whose callee the simplifier found (a virtual call of a new object, a function from a constant table, one passed to an inlined function) is inlined, and the pipeline starts again behind `canon`, at most 4 times |
| `promote-again`, then `float-parameters`, `trivial-again`*, `simplify-again`*, `vector-constants-again` (x86-64, arm64), `dead-stores-again` | `-O1` | promotion again, now also of 16 bytes used as a vector and by its lanes; a block parameter that carries a float's bits carries the float |
| `tail-recursion-again`, `trivial-recursion`* | `-O1` | `return x + f(y)` is a jump to the start with the sum so far in a parameter |
| `null-checks` | `-O1` | a compare with null of a pointer that was read or written through before is known |
| `narrow-parameters`, `simplify-narrowed`* | `-O1` | a loop's 64-bit value that needs only 32 |
| `switch-values` | `-O1` | a switch that only chooses values is a range check and arithmetic, or a load from a table of constants |
| `loop-states`, `simplify-states`* | `-O2` | a loop that keeps a flag, which every round leaves or sets to one of two numbers, is a loop for each and does not test it (a reader that pairs up what it reads); up to 48 instructions without a call, not for size |
| `thread-branches`, `condition-merge` | `-O1` | a branch that the way to it decides, by a constant (also through up to 32 blocks that only hand values on) or by an earlier branch, is not made there, with a copy of up to 8 instructions in front of it; then `a && b`, `a \|\| b` as one compare chain (arm64: `ccmp`), and two compares of an integer with constants that hold for one interval as one (`c >= '0' && c <= '9'`: `c - '0' < 10`) |
| `unread-stores` | `-O1` | a store to a frame slot whose bytes no path from it reads goes; slots of at most 64 bytes |
| `redundant-extensions-early` | `-O1` | arm64: as `redundant-extensions`, so that `if-conversion` does not count them as an arm's work |
| `if-conversion` | `-O1` | small diamonds and triangles become selects (`csel`, `cmov`), a clamp both of its choices, `a < b && c < d` of floats one value; the last test of `p && q` is the value itself, no branch to a 1 and a 0; `bit ? -x : x` of floats the bit xor'ed into the sign (x86-64) or a `fcsel` (arm64, where an arm of four instructions goes too); `c ? p->x : p->y` one load at a selected offset; arm64: one load of bytes that can be read anyhow (`is_long ? data : this`), two beside what was loaded (the second of two keys); arm64: `if (p && q) x = y` is one choice by both conditions (`ccmp`); `if (c) s += x` in a loop adds `c ? x : 0` (also `-`, `or`, `xor`), and a minimum or maximum that a loop carries is a select where it is of integers, not of floats; not a choice of where the next round of a loop loads from, except (arm64) the two ends of a binary search |
| `unroll-converted`, `simplify-unrolled`*, `unroll-folded`*, `simplify-folded`* | `-O1` | unrolling of loops if-conversion made straight |
| `constant-division` | `-O1` | an integer division or remainder by a constant is a product (`include/vir/integer-division.h`); `a / b` and `a % b` share one quotient, whatever b is; a divisor that is a power of two on every way to it is a shift; a pointer difference is exact ([expr.add]/5): a shift and a product, or nothing where only compared |
| `demanded-bytes-summed` | `-O2` | in front of the vectorizer: a sum kept in a `short` or a `char` is one of `int`, extended where it is read behind the loop |
| `copied-fields` | `-O2` | in front of the vectorizer: a record of two 4-byte fields that a loop copies as one number of 8 bytes (`Point p = from[i]`) is loaded and stored field by field |
| `vectorize` | `-O2`, not `-Oz` | the loop vectorizer, below |
| `vectorize-rest`* | `-O2`, not `-Oz` | the bytes a vector loop of 16 a trip leaves, and all of a shorter row, four at a time |
| `simplify-vectorized`* | `-O2`, not `-Oz` | a constant count folded: no rest behind a vector loop that leaves none |
| `hoist-loop-constants` | `-O1` | constants that cost instructions made once in front of an innermost loop, or of a nest that has few; arm64: the address of the table that an interpreter's blocks jump through, once in the function |
| `dead-params`, `join-blocks` | `-O1` | unused block parameters; blocks with one way in |
| `lane-moves-late`, `simplify-moved`*, `dead-stores-moved` | `-O1` | `lane-moves` again and what it leaves |
| `vector-scalars` | `-O1` | a number that only goes between memory and vectors is a float |
| `wide-logic` | `-O1` | bytes or halves side by side that are each the and, or or xor of two others side by side, or of one and a constant, are done 4, 8 or 16 bytes at once (a cipher's block and its key) |
| `merge-stores`, `pair-stores` | `-O1` | constants, one value, or a vector's two lanes stored side by side are one store, two 64-bit ones where a loop stores a value from in front of it |
| `overwritten-stores` | `-O1` | a store another store covers before any read |
| `const-calls` | `-O1` | calls of `floor`, `ceil`, `trunc` and of functions declared `const` with the same arguments are one; of a constant, they are its value; `pow(x, 1)`, `pow(x, 0)` and `pow(1, x)` need no call, nor does `pow(x, 2)` with `-fno-math-errno` (the call sets `errno` when the square overflows); `__builtin_powi` with a constant exponent is its multiplications, not at `-Oz` |
| `factor-sums`, `simplify-factored`* | `-O1` | `a*x + b*x` |
| `x86-operators`, `lane-moves-joined`* | `-O1` | x86-64's own operator rules (`arch/x64/vir/operators.cpp`), and `lane-moves` over the joins they make |
| `wasm-operators` | `-O1` | WebAssembly's own operator rules (`arch/wasm/vir/operators.cpp`): `extmul`, `andnot`, a splat of bytes |
| `lane-division` | `-O1` | x86-64: 16-bit lanes divided by a constant as a product (the lowering has no other way) |
| `integer-addresses` | `-O1` | an address computed as an integer (`*(int *)(tagged - 1 + 8)`) is a pointer and an offset, which every access then folds |
| `address-clone`, `row-offsets`, `address-offsets` | `-O1` | x86-64: accesses fold a shared address as their displacement, and the constant in front of or in an index |
| `fused-chains` | `-O1` | x86-64 with FMA, on a CPU whose addition is faster than an fma (`fused_addend_waits`, `include/arch/x64/tuning.h`): a sum that a loop carries is a product and an addition again |
| `multiply-steps` | `-O1`, not `-Oz` | x86-64: a product by a constant that two of `lea`, `shl`, `add` and `sub` make (24, 45, 31, 33) is those |
| `carry-placement` | `-O1` | a carry or borrow test right behind its addition, whose flags the lowering reads |
| `wide-stores` | `-O1` | x86-64 with AVX, behind `hoist-loop-values`: a loop that stores one 16-byte vector twice side by side stores 32 bytes |
| `group-invariants` | `-O1` | the terms of a sum, a product or a bitwise operation that a loop does not change are one value, which `hoist-loop-values` then computes once |
| `strided-indexes` | `-O1` | `p[i * stride + k]`, with a stride from in front of the loop, has a counter that grows by the stride; also makes a number of 32 bits one of 64 |
| `hoist-loop-loads-early`, `hoist-loop-values`, `pointer-inductions`, `loop-bases`, `induction-offsets`, `dead-params-again`* | `-O1` | one counter where several move together; what a loop does not change of an index goes to the base |
| `sink-loop-stores`, `promote-sunk`*, `trivial-sunk`*, `if-conversion-sunk`*, `simplify-sunk`* | `-O1` | a variable in memory that every round of a loop stores is a value in the loop, stored once at each way out; not where a round may store nothing, or another access may touch the bytes |
| `steady-parameters`, `simplify-steady`* | `-O1` | a loop's variables that every round leaves with the constant they entered with, alone or together, are those constants (Misc/whetstone's integer module) |
| `delete-loops-hoisted`, `simplify-hoisted`* | `-O1` | `delete-loops` again, for a loop whose work was hoisted in front of it whole |
| `unroll-left`, `simplify-left`* | `-O2`, not `-Os`, `-Oz` | full unrolling of the scalar loops of 9 to 16 rounds that the vectorizer did not take, up to 256 instructions, and of a vector loop of one round |
| `unroll-two` | `-O2` | vector loops unrolled by two |
| `unroll-counted` | `-O2`, not `-Os`, `-Oz` | several rounds at a time of a small loop whose count is known when it starts (options below); shares `loop-rounds.h` with `unroll-two` |
| `simplify-counted`* | `-O2` | the rounds of a constant count; in front of `hoist-loop-constants-again`, whose addresses the simplifier would fold back |
| `address-offsets-unrolled`* | `-O2` | the copies' `i + 1` as displacements |
| `hoist-loop-constants-again` | `-O1` | |
| `hoist-loop-addresses`, `hoist-loop-loads` | `-O1` | see the options below |
| `separate-loops` | `-O1` | two nested loops that go back to one block get a header each |
| `guard-loops` | `-O1` | a loop's first test also in front of it, when a load or a store of its body can then leave the loop (`-fno-rotate-loops`) |
| `rotate-loops`, `hoist-loop-loads-rotated`*, `hoist-loop-values-again` | `-O1` | a loop's test at its end, when the test is short or a load can then leave the loop |
| `loop-carried-loads` | `-O1` | `*p += a[i]` carries the sum in a register and still stores it each round; also past several stores to it in a round |
| `address-clone-unrolled` | `-O2` | x86-64: the load and the store of an unrolled round each have an address of their own again, behind `simplify-counted`, which shares it, and behind the hoisters |
| `joined-loads` | `-O1` | a load whose bytes every way to it has just stored or loaded takes that value along in a register; a loop's first load of a global moves in front of the loop when each round hands on what it stored |
| `address-sink-late` | `-O1` only | x86-64 |
| `address-sink-indexes` | `-O1`.. | arm64: base + index, by 1 or the size of the access, in each access; a base that is a sum is made once |
| `count-down` | `-O1` | a counter that only its loop's test reads counts the rounds left down to 0: the step's flags are the test, and the bound needs no register.  Not yet (`src/test/vir/pass/count-down/keep-todo-*`): `<=`, a bound divided by a step, a loop without a guard |
| `step-compare` | `-O1` | `n-- > 0` as a compare of the stepped value, whose flags x86-64 reads |
| `increment-sink` | `-O1` | see the options below |
| `float-extremes` | `-O0` | x86-64: a strict float compare and the select of its operands are `minss` or `maxss` |
| `slp` | `-O2` | x86-64, arm64: what straight code computes several times alike (the re and im of a butterfly, the elements of a small matrix, two terms of a sum) is computed once, in lanes: two doubles or longs, four floats or ints, or two floats (an x and a y, also when joined to one number of 8 bytes) in half a vector, also two numbers that a loop carries round (the smallest x and y of points), and two compares of floats in a chain, which become one and one branch, and the terms of a sum of integers, eight neighbours in memory or more or what is computed alike of such (`-fslp-vectorize`).  Not yet (`src/test/vir/pass/slp/keep-todo-*`): bytes and shorts, the terms of a sum of floats, vectors of 32 bytes |
| `branch-sink` | `-O1` | a value that only one way out of a branch reads is made on that way; arm64: a compare moves over a store to the branch that reads it, and over another compare to its select, or to the `and` or `or` that joins the two.  Not yet (`src/test/vir/pass/branch-sink/keep-todo-*`): a load, a copy for each of two ways |
| `load-sink` | `-O1` | x86-64: a load moves to right before its one reader, which then reads memory itself.  Not yet (`src/test/vir/pass/load-sink/keep-todo-*`): a float compare's or conversion's load, one from another block |
| `chosen-operands` | `-O1` | arm64: `c ? s + x : s`, in a sum whose term before was chosen too, is `s + (c ? x : 0)`, also with `-`, `or` and `xor`: each term waits for one operation of the one before |
| `sum-order` | `-O1` | the terms of a chain of sums, or of an `and`, `or` or `xor`, are joined in the order in which they are there, when the result is there earlier for it |
| `carry-chains` | `-O1` | x86-64 and arm64: a sum or difference of more than one word is `adc` or `sbb` (`sbc`), with the carry of the word before still in the flags (`-fno-carry-flags`: off) |
| `hoist-small-constants` | `-O1` | arm64: the small numbers that are no immediate (a factor, what is stored, a mask that is no run of ones), made once in front of a loop (`-fno-hoist-loop-constants`: off) |
| `shared-bases` | `-O1` | arm64: loads and stores near each other through one index (the rounds of an unrolled loop) share the sum of base and index, and each has an offset |
| `shared-constants` | `-O1` | a floating-point constant that a block reads more than once without a call between is loaded once, at most six at a time |
| `byte-loads` | `-O1` | a number put together from bytes loaded side by side is one load, with a `bswap` for the opposite order (not under `-mstrict-align` unless known to be aligned) |
| `byte-order` | `-O1` | shifts, masks and ors that put a number together from another's bytes are that number, its `bswap`, or a product that repeats a byte |
| `rotate-form` | `-O1` | x86-64: rotates |
| `scaled-indexes` | `-O1` | x86-64: an index that several loads and stores scale by 2, 4 or 8 is scaled in each one's address, not in a register |
| `wide-products` | `-O1` | x86-64: both halves of a 128-bit product from one `mul` |
| `shift-counts` | `-O1` | a shift reads its count from in front of an extension, or of a mask that keeps all the bits it reads |
| `bit-tests` | `-O1` | arm64: `x & (1 << k)`, of which only its being zero is asked, is `(x >> k) & 1`: no register for the 1, and a branch is a `tbz` |
| `late-errors` | `-O0`, required | changes nothing but with `-fvcc-kernel`: reports what is an error only now, a call that is left of a function declared with `error` (`warning`: a warning) and an operand of assembly that is still no constant (`codegen/vir/late-errors.cpp`) |
| `compact` | off | only with `-fvir-passes=+compact` |
| `redundant-extensions` | `-O1` | see the options below |
| `demanded-bytes` | `-O1` | an extension or mask that changes only bytes nobody reads is its operand; x86-64 System V narrow parameters come extended.  Not done: a variable shift's range, bits instead of bytes, `bswap` |
| `widen-counters` | `-O1` | x86-64 and arm64: an `int` counter that its loop extends to index with is counted in 64 bits, and an inner one that is extended behind its loop |
| `falling-indexes` | `-O1` | x86-64: what is left of a number when a loop's counter is taken from it (`r[k - i]`) counts down by itself |
| `common-values` | `-O1` | x86-64 and arm64: an integer that a dominating instruction has made is that one's: what the loop rows above made more than once |
| `dead-values` | `-O1` | what the rows above left without a reader goes |
| `assumptions` | `-O1` | a branch to `__builtin_unreachable`, or what `__builtin_assume` and `[[assume]]` make of a false condition, goes once the simplifier has read it; what it says of the low bits of a value just loaded stays with the load |
| `switch-tree` | `-O0` | a `switch` that no one jump table does is a search by halves over tables and rows of three compares; neighbouring cases that go to one place are one; from `-O1`, three compares and more that go to one place within a word are a bit of a constant |
| `merge-blocks` | `-O1` | equal blocks that end in a trap, a return, or a jump to one place with the same values are one: the reports of a library's checks after inlining, `return false` in many places |
| `early-returns` | `-O1` | a jump to a block that only returns the value passed to it is a return: a way that is done at once then needs no frame, which is made where the work begins |
| `dispatch-copies` | `-O2`, not for size | a short block that several ways reach and that ends in a computed `goto` is copied for each that jumps to it: the processor guesses where a `goto` leads from the jumps in front of it, and one that stands for both outcomes of a test was wrong twice as often in half of the code's possible positions |
| `place-blocks` | `-O1` | a block that an edit put behind all others goes to where it runs: the allocator goes through the blocks in order and takes an edge back for a loop's |
| `cold-blocks` | `-O1` | blocks from which every path traps and landing pads are marked `cold`; the layout puts them behind the others |

After the table: register allocation (`vir/register-allocation.cpp` and
`vir/register-allocation/`,
SPEC-vir.md 15; a constant that both ways out of a branch make, and the moves
for a loop's next round, go in front of the compare), the lowering (`arch/*/vir/`: block layout, loop rotation,
shrink-wrapping) and the clean-ups on records.  `-g` changes no code.

### The vectorizer (`-O2` and up)

- **The loop vectorizer** (`vir/pass/vectorize.cpp`, SPEC-vir.md 7.5):
  innermost loops of straight-line bodies with 4- and 8-byte elements at
  constant strides become 128-bit vector loops (x86-64, 32- and 64-bit elements side by side: up to
  256 bits with AVX2, 512 for Zen 5, or as `-mprefer-vector-width=` says) in front of the scalar loop,
  which runs the rest (NEON on arm64, SSE2 on x86-64); inductions, integer
  sums (also of 4-byte elements in 8 bytes, of elements of 1 and 2 bytes, of products of two of those, and of how far bytes are apart; a sum
  that only 16 bits are read of is one of 16-bit lanes, as `s += (short)(a[i] * v)`),
  and, or, xor (each of up to four terms a round), the smallest and largest, counted comparisons (`n += a[i] < b`) and ordered floating-point
  reductions (no reassociation); shifts by a constant, `int` from `float` and the
  smaller or larger of two floats have lane forms.  A loop whose
  accesses it cannot prove separate stays scalar; so does a loop that is only
  a search (a maximum and its index), and one whose elements at a stride cost
  more to put together and take apart than its lanes save.  Elements that are every
  field of an array's records (two fields of 4 or 8 bytes, four of 4: points, boxes, complex
  numbers), or four side by side of a longer row (`m[i][0]` to `m[i][3]`), are whole vectors and
  shuffles, and the records of two arrays are told apart by one
  test at run time.  On arm64, stores of 2 bytes that are apart (`out[i * 8] = x`) take their lanes
  out of 32-bit ones.  Arrays that may be the same memory are told apart when the loop is entered, unless
  the types they are accessed as do it: up to 8 pairs, in a long loop one for each 4 instructions.  Comparisons joined by `&&` and `||` are lanes, and are counted.  Loops over 1- and
  2-byte elements become eight lanes (`i16x8`) when the stored values need only
  add, subtract, multiply, and, or and xor, at unit strides; a right shift by a
  constant too where the value is known to fit 16 bits (`a * b + 128` of two bytes),
  and the smaller or larger of two such values (`min(x + a, 255)` stored in a byte
  is the narrowing itself).  An index `off + i` of 32-bit
  unsigned values counts as linear, behind a run-time test that it does not
  wrap in the vector iterations.
- **Sorted tables** (`vir/pass/sorted-table.cpp`, the `sorted-table` row in
  front of the vectorizer, `-fsorted-tables`): a loop with a constant bound
  that compares a value with the elements of a constant array (`<`, `<=`, `>`,
  `>=`, signed or unsigned, either way round) and leaves at the first one the
  comparison fails for.  When the 8 to 1024 elements the loop can reach are in
  the order that makes the comparison hold for the first of them and fail from
  there on, `ceil(log2 n) + 1` loads, compares and selects compute the index
  the loop ends with; the loop is then entered there, where its own tests end
  it, and its latch is a trap.  The elements come from the compiler
  (`vir::SimplifyHost::constant_integers`: an array the unit defines, const,
  not weak, integer constants).  48 limits, 60 million random keys: 1.67 s
  before, 0.24 s after; clang 18 `-O2` 0.92 s, gcc 13 `-O2` 1.47 s.  A loop
  that usually ends at its first elements was faster as it was (8 elements is
  the least taken).  Not yet: a search for an equal element, a record's field,
  a table reached through a pointer.
- **Search loops** (`vir/pass/search-loops.cpp`, the `search-loops` row, after
  the vectorizer and under `-fvectorize`): a loop that stops at the first
  element that compares some way with a key (`for (i = k; i < n; i++) if (a[i]
  == key) break;`) reads two 16-byte vectors a round.  The loop reads nothing
  after its first match, so the vector loop starts once the element's address
  is a multiple of 32 (an aligned load stays in the page of its first element)
  and leaves to the loop as it was, at the round's first index, when a lane
  matches or less than a round is left.  Taken: 4-byte elements with any
  comparison, 2- and 1-byte elements with `==` (bytes in 32-bit lanes: a lane
  holds the key when `x - 0x01010101 & ~x & 0x80808080` is not 0, x the lane
  xor the key in each byte); an index of 32 or 64 bits or a
  pointer that walks; a bound (`<`, `!=`) or none (a sentinel).  4096
  elements, the key at a random index, seconds before and after, clang 18 and
  gcc 13 at `-O2`: long index 0.24, 0.14 (0.15, 0.26); pointer 0.26, 0.11
  (0.17, 0.25); `short` 0.26, 0.08 (0.16, 0.26); bytes 0.26,
  0.06 (0.17, 0.27); `int` index with a return
  0.27, 0.11 (0.17, 0.25).  A loop of rounds (K
  elements tested one after the other, a count of rounds: libstdc++'s
  `std::find` has four a round) walks the aligned 32-byte chunks from the one
  its first element is in and returns to the loop as after the rounds in front
  of the chunk it stopped at; the key may be a load of a slot (the C++ path
  leaves `std::find`'s there).  `std::find` over 4096 ints and 4096 shorts:
  0.34, 0.15 (clang 0.32, gcc 0.35; the loop written out in C).  Not yet: 8-byte elements, 256-bit
  vectors, a record's field, a key that is converted inside the loop (arm64, a
  `short` key), a round whose bytes are no power of two, two conditions a
  round (`strchr`).
- **Loop constants** (`vir/pass/hoist-loop-constants.cpp`): in an innermost loop
  without calls, up to six constants that cost instructions each round (a
  symbol's address, a floating-point constant, an operand of a compare or of integer
  arithmetic that is not an immediate, as a hash's multiplier) are made once in front of the loop.
  A nest with at most four of them in general registers has them made in front of all of it.
  arm64 has the registers for twelve and eight, and keeps up to four floating-point ones in d8-d15 in
  a loop with calls (`TargetTraits`, `include/vir/target-traits.h`).

Neither runs under `-mgeneral-regs-only` (the kernel's flag).

### The CPU to tune for (x86-64)

`-mtune=CPU`, else `-march=CPU`, picks a row of `include/arch/x64/tuning.h`; `native` is the host's
CPU, and one without a row is `generic`.  It changes how fast the code is, never which instructions it may
use.  A property there is one that differs between CPUs and was timed on the ones that have it: the
registers a vector loop spreads an integer sum over (2, on Zen 5 4), the locked `or` in place of `mfence`, the
`xor` in front of `bsf` and `blsr` (Zen 5).  `x & (x - 1)` is `blsr` wherever `-mbmi` allows it.
Measurements and what is missing: `RESEARCH-x86-tuning.md`.

## Options for one optimization

Each `vroom::Optimization` is `-fNAME` and `-fno-NAME`, on from its level
up.  An option overrides the level whatever their order.

| Option | From | What it does |
|---|---|---|
| `-frotate-loops` | `-O1` | a loop's test at its bottom: in VIR when the test is short or a load can then leave the loop (`rotate-loops`), else in the lowering's block order |
| `-freorder-blocks` | `-O1` | what a branch seldom goes to stands behind the other blocks, and the function's return in front of it: a way for a null pointer or a negative number, one for two equal numbers or pointers (not a test for a named object, `p == &type`), one that returns an error, one that calls or returns where the other goes on (`vir/branch-prediction.cpp`; GCC's chances), where fewer jumps are taken then |
| `-fshrink-wrap` | `-O1` | the prologue moves to the paths that need a frame (arm64: not with unwind tables; x86-64: a frame without rbp) |
| `-finline`, `-finline-functions` | `-O1` | calls of functions of the unit are inlined (`-fno-inline`, `-fno-inline-functions`: only `always_inline` ones; `__NO_INLINE__` is then defined).  As clang, `-f[no-]inline` decides where both are given, whatever their order |
| `-fvectorize` (`-ftree-vectorize`) | `-O2` | the loop vectorizer |
| `-fslp-vectorize` (`-ftree-slp-vectorize`) | `-O2` | straight code in lanes (`slp`) |
| `-fhoist-loop-constants` | `-O1` | (`vir/pass/hoist-loop-constants.cpp` for loops the vectorizer leaves, the vectorizer's own for the loops it makes) an innermost loop's constants made once in front of it: symbol addresses, float constants, operands of compares and integer arithmetic that are no immediate, vector splats of a constant (in a loop without calls) |
| `-funroll-loops` | `-O2`, not `-Os` or `-Oz` | VIR: a small loop whose number of rounds is known when it starts runs 2, 4 or 8 of them at a time, the most that stay within 28 instructions, then the rest one by one (`vir/pass/unroll-counted.cpp`).  The rest of a vectorized loop (`short` on its header) stays |
| `-fhoist-loop-values` | `-O1` | VIR: pure arithmetic that a loop repeats on values it does not change is made once in front of it (`vir/pass/hoist-loop-values.cpp`), also where a round might not reach it (undefined overflow is then defined); an integer division only when the loop always runs it.  When too many values would live through the loop only divisions and square roots go |
| `-faddress-clone` | `-O1` | x86-64: a pointer plus a constant that several accesses use is added again at each (`-fno-address-clone` keeps one shared `lea`) |
| `-fdelete-null-pointer-checks` | `-O1` | VIR: a pointer that was accessed is not null, and a later check of it goes (`vir/pass/null-checks.cpp`); off for code whose address 0 is memory, as the Linux kernel asks |
| `-fsink-increments` | `-O1` | VIR: an `add`, `sub` or `ptradd` of a constant moves behind its base's last use in the block (`vir/pass/increment-sink.cpp`), and behind the integer compare of a load that it would stand between, so the old and the new value are not both live (zlib's `*out++ = *from++`) and the compare reads its second load from memory; never past a reader of the sum |
| `-fhoist-loop-addresses` | `-O1` | VIR: in an innermost loop without calls, a pointer addition of a base and a non-constant index that the loop does not change (with the extensions and scalings that make them) is made once in front of the loop (`vir/pass/hoist-loop-addresses.cpp`), at most four to a loop: Stanford/Puzzle's `p[i][j]` row address |
| `-fhoist-loop-loads` | `-O1` | VIR: a load in a natural loop with one preheader, in a block that dominates every back edge and exit, whose address is constant offsets from a value defined outside and that no store of the loop may write moves in front of the loop with its address additions (`vir/pass/hoist-loop-loads.cpp`).  No call, atomic, barrier, asm, `memcpy` or `memset` in the loop; only a store to the same base value at a disjoint offset or with another nonzero alias tag (`-fstrict-aliasing`, SPEC-vir.md 7.2) passes, or one that cannot reach the bytes: one of the two in the function's own frame and the other from a parameter or a global, or one of them the function's result, whose address goes nowhere else (`vir/alias.h`, `pointers_distinct`); a store through another pointer stops it |
| `-fcarry-flags` | `-O1` | an unsigned carry or borrow test reads the flags of its addition or subtraction (`-fno-carry-flags` compares again) |
| `-fredundant-extensions` | `-O1` | VIR: an `ext` of the same type or an `and` with a mask whose operand already fits, by known bits through block parameters and loops, is its operand (`vir/pass/redundant-extensions.cpp`) |
| `-fsorted-tables` | `-O2` | VIR: a loop that walks a sorted constant table of integers to the first element that ends it (`for (i = 0; i < N; i++) if (v <= table[i]) break;`) is a binary search of selects in front of the loop (`vir/pass/sorted-table.cpp`) |
| `-fstrict-aliasing` | `-O1` | type-based aliasing, as clang's default (off for `*-windows-msvc`, as there): a load or store carries an alias class from its C type (signed and unsigned share one, an enum is its underlying type, all pointers are one), and a store of one class does not write what a load of another reads (the tag of VIR's `load` and `store`, SPEC-vir.md 7.2, `vir::may_alias`): the simplifier's load forwarding keeps a load across it (vir/pass/simplify/load-forwarding.cpp) and `-fhoist-loop-loads` moves a load past it.  Character types, records, unions, vectors, atomics, copies and `memcpy` alias everything, as does any access through a union member.  A TU with a `may_alias` attribute has none (the type does not keep the attribute; in C++ one of a union does not count).  C++ tags what a glvalue of a scalar type reads or writes (`sema/lower/aliasing.cpp`) |

Besides these, the options clang has: `-fno-jump-tables`,
`-fno-optimize-sibling-calls`, `-fomit-frame-pointer`.

## Developer options for VIR

`-fvir-*` options are aids for testing and measuring VIR.  They are accepted
by v++ and vcc alike.  They work at every level.

| Option | What it does |
|---|---|
| `-fvir-verify` | the verifier runs on every function built; a rejected one is an error, the verifier's messages on stderr |
| `-fvir-reread` | C++ and Rust: the unit is written as bytes, as an object for link-time optimization has it (PLAN-lto.md), and code is generated from what is read back; the output is the same |
| `-fvir-dump` | each function's VIR on stderr |
| `-fvir-dump-after=PASS[@F]` | after row PASS (`canon` or a later VIR pass), each function (or F) on stderr as a unit of its own that `virtest` reads (`vtest vir-roundtrip` splits and checks them); `all`: after each row that ran, which `virtest --equiv-dump` compares row by row (`vtest vir-equiv`) |
| `-fvir-report` | a line per function on stderr: `vir: F: lowered, N spills`, or why not |
| `-f[no-]vir-check` | the allocation checker on every function, at every level. Without the option it runs in a compiler built with `VCC_CHECK_ALLOCATION`, as CI's jobs do; a failure is an internal error (status 70) naming the function |
| `-fvir-check-fails` | the allocation checker runs and fails, to test what a failure does |
| `-fvir-stats` | per TU on stderr: functions through VIR and why the others failed |
| `-fvir-passes=ITEMS` | leave out (`-NAME`), select (`only=A+B`), add (`+NAME`), check (`verify`, `verify=A+B`, `analyses`) or time (`time`, printed with `-fvir-stats`) the builder's passes; `codegen/vir/pass-table.cpp` |
| `-fvir-bisect-limit=N`, `-f[no-]vir-bisect-print`, `-fvir-bisect-function=NAME` | clang's `-opt-bisect-limit` for wrong code: a pass that offers items (slot promotion: each slot) transforms only the first N of a function, `-fvir-bisect-print` names each (`BISECT: running #k pass=P ...`), `-fvir-bisect-function` limits the count to one function; binary search N for the first bad item |
| `-fvir-vectorize-report` | a line per innermost loop the vectorizer looked at: vectorized, or why not |
| `-fvir-ccmp=select\|all\|none` | which compare pairs the condition merge joins: where if-conversion follows (default), every pair, none |
| `-fvir-probe=MASK` | a `nop` after each allocator edit of the kinds in MASK (bits 0-7 on both targets; x86-64 adds 8 definition store, 9 lowering, 10 edge exchange), to count them by instructions retired (`arch/a64/vir/moves.cpp`, `arch/x64/vir/moves.cpp`) |
| `-fvir-map` | x86-64: each allocator edit between `# vl-site` and `# vl-end` comments in the assembly, and the allocator's decisions (`vl-function`, `vl-entry`, `vl-slot`) on stderr |
| `-fvir-map-function=NAME` | x86-64: `-fvir-map` and `-fvir-probe` in function NAME alone; never changes another function's code |

The test suites take the level as an option (`vtest vcc -O 1`, TESTING.md).
How fast the generated code is, against clang, is measured with
`vtest speed` (TESTING.md); the order of the goal is clang's `-O0`, then `-O1`, then `-O2`.
