# Optimization passes

`v++` improves your program in small steps called passes. Each pass looks for one thing, such as a loop that can be written out or a value that's computed twice, and rewrites it. This page lists all of them; each has a page of its own with an example and a link to its source code.

[Optimization level](options/optimization-level.md) shows which passes each `-O` level runs.

<figure class="vd-figure">
--8<-- "doc/manual/diagrams/optimization-passes.svg"
</figure>

## How to read the examples

Passes work on VIR, the form that `v++` turns your program into before it makes machine code. The examples show the same function in VIR before and after the pass, with the lines that differ highlighted.

```rust
func @_Z4workb %s0 {
  slot $0 size 4 align 4
b0:
  v0:i64 = param 0.0
  v1:i32 = trunc v0
  store.4 $0, v1 align 4
  v2:i32 = icmp.ne v1, 0
  brif v2, b1, b2
b1:
  br b2
b2:
  ret
}
```

| In VIR | Meaning |
| --- | --- |
| `v1:i32 = trunc v0` | a value, its type and how it's computed; a value never changes afterward |
| `b1:` | a block: code that runs from its first line to its last |
| `b1(v4:i32):` | a block that gets a value from whoever jumps to it |
| `br b2`, `brif v2, b1, b2` | a jump to `b2`, and one to `b1` or `b2` depending on `v2` |
| `slot $0 size 4` | 4 bytes of the function's stack frame, for a local variable |
| `load.4s`, `store.4` | read or write 4 bytes of memory; `s` and `u` say how a number is extended |
| `ptradd v0, 8` | an address 8 bytes after `v0` |
| `ext.4s`, `trunc` | make a 32-bit number wider, or a 64-bit one narrower |
| `align`, `tag`, `nsw`, `finite` | what the compiler knows about an access, an addition, or a loop |

Values are numbered again after each pass, so `v5` before and `v5` after can be different values. [VIR](vir/index.md) explains the whole language, with [every instruction](vir/instructions.md).

## See the passes at work

`-fvir-dump-after=all` prints every function after every pass:

```console
$ v++ -O2 -fvir-dump-after=all -fvir-dump-only -S -o /dev/null main.cpp 2> passes.txt
```

Each part of `passes.txt` starts with a line such as `; function _Z4workb after promote`. The part in front of it shows the function before the pass. Give the name of a pass instead of `all` to print that one only.

A function that others may inline goes through the passes twice: once to get it ready for that, and once for itself. A pass that did its work the first time finds nothing left the second time.

To leave a pass out, put a minus sign in front of its name:

```console
$ v++ -O2 -fvir-passes=-if-conversion main.cpp
```

These options are for studying the compiler and for finding bugs in it. Don't put them in a build.

## All passes

### Memory

| Pass | What it does |
| --- | --- |
| [`aggregate-copy`](passes/aggregate-copy.md) | Avoids copying a struct through a temporary. |
| [`byte-loads`](passes/byte-loads.md) | Makes one load of a number that's put together from single bytes, with a byte swap when the bytes are in the other order. |
| [`dead-stores`](passes/dead-stores.md) | Removes a store to a frame slot that nothing reads, and the slot with it. |
| [`float-parameters`](passes/float-parameters.md) | Keeps a floating-point number in a floating-point register while a loop carries it. |
| [`joined-loads`](passes/joined-loads.md) | Removes a load when every way to it has just loaded or stored the same memory. |
| [`load-sink`](passes/load-sink.md) | Moves a load to right before the one instruction that uses its value. |
| [`merge-slot-stores`](passes/merge-slot-stores.md) | Fills a frame slot with one store when it's filled in pieces and then read whole. |
| [`merge-stores`](passes/merge-stores.md) | Makes one store of several constants, or copies of one value, that go side by side in memory. |
| [`overwritten-stores`](passes/overwritten-stores.md) | Drops a store when a later store in the same block replaces it, and nothing reads the memory in between. |
| [`pair-stores`](passes/pair-stores.md) | Stores a vector once instead of storing its two halves side by side. |
| [`promote`](passes/promote.md) | Keeps a local variable in registers instead of in memory. |
| [`shared-constants`](passes/shared-constants.md) | Loads a floating-point constant once when a block uses it more than once. |
| [`slot-address-loads`](passes/slot-address-loads.md) | Chooses between two loaded values instead of between two addresses. |
| [`slot-forwarding`](passes/slot-forwarding.md) | Replaces a load from a frame slot with the value that was just stored there. |
| [`slots-around-calls`](passes/slots-around-calls.md) | Keeps a variable in registers, except around calls that seldom run and get its address. |
| [`unread-stores`](passes/unread-stores.md) | Removes a store to a frame slot when no path from it reads those bytes before the function ends or writes them again. |
| [`unused-allocations`](passes/unused-allocations.md) | Removes memory that a function allocates and fills in but never reads. |
| [`wide-logic`](passes/wide-logic.md) | Joins bytes that go side by side with others, 4, 8 or 16 at once. |

### Arithmetic

| Pass | What it does |
| --- | --- |
| [`arm64-asm`](passes/arm64-asm.md) | Turns an `asm` statement that's one vector instruction, such as an intrinsic of `<arm_neon.h>`, into that instruction. |
| [`bit-tests`](passes/bit-tests.md) | Tests a bit whose number isn't a constant by shifting it down to the lowest place. |
| [`byte-order`](passes/byte-order.md) | Recognizes shifts and masks that reverse a number's bytes, and uses the processor's own instruction for it. |
| [`carry-chains`](passes/carry-chains.md) | Adds numbers of more than one word with `adc`, which takes the carry from the word before straight from the processor's flags. |
| [`carry-placement`](passes/carry-placement.md) | Moves the test for a carry to right behind the addition that made it. |
| [`chosen-operands`](passes/chosen-operands.md) | Adds a term or 0 to a sum that goes on with the term or without it. |
| [`common-values`](passes/common-values.md) | Reuses an integer that the function has already computed. |
| [`constant-division`](passes/constant-division.md) | Replaces a division or remainder by a constant with a multiplication and shifts. |
| [`constant-questions`](passes/constant-questions.md) | Answers what `__builtin_constant_p` and `__builtin_object_size` still ask after inlining. |
| [`demanded-bytes`](passes/demanded-bytes.md) | Drops an extension or a mask when nobody reads the bytes that it changes. |
| [`factor-sums`](passes/factor-sums.md) | Changes `a * k + b * k` into `(a + b) * k`, which saves a multiplication. |
| [`float-extremes`](passes/float-extremes.md) | Computes the smaller or larger of two floating-point numbers with one instruction (`minss` or `maxss`) instead of a comparison followed by a choice. |
| [`fold-constants`](passes/fold-constants.md) | Computes an instruction at compile time when all its operands are constants. |
| [`fused-chains`](passes/fused-chains.md) | Splits a fused multiply add back into two instructions when a loop carries the sum. |
| [`multiply-steps`](passes/multiply-steps.md) | Multiplies by a constant with two shorter instructions, such as an `lea` and a shift. |
| [`narrow-parameters`](passes/narrow-parameters.md) | Keeps a value in 32 bits when a loop carries it in 64 and only the lower half is ever read. |
| [`redundant-extensions`](passes/redundant-extensions.md) | Removes an extension or a mask when the value already fits. |
| [`rotate-form`](passes/rotate-form.md) | Recognizes a rotation that's written as two shifts, and uses the processor's rotate instruction. |
| [`shift-counts`](passes/shift-counts.md) | Lets a shift read its count without converting it first. |
| [`simplify`](passes/simplify.md) | Is the pass that does the most. |
| [`sum-order`](passes/sum-order.md) | Adds the terms of a sum in the order in which they're ready. |
| [`wide-products`](passes/wide-products.md) | Gets both halves of a 128-bit product from one multiplication. |
| [`x86-population`](passes/x86-population.md) | Writes out a count of one bits for a processor without the `popcnt` instruction. |

### Branches

| Pass | What it does |
| --- | --- |
| [`assumptions`](passes/assumptions.md) | Removes the branches that `__builtin_unreachable`, `__builtin_assume` and `[[assume]]` leave, after the simplifier has used what they say. |
| [`branch-sink`](passes/branch-sink.md) | Computes a value on the one way out of a branch that needs it. |
| [`cold-blocks`](passes/cold-blocks.md) | Marks the blocks that always end in a trap or a call that doesn't return. |
| [`condition-merge`](passes/condition-merge.md) | Makes one branch of two that share a destination, as `a && b` and `a || b` do. |
| [`dead-branches`](passes/dead-branches.md) | Removes a branch when both its ways do nothing and meet again with the same values. |
| [`default-cases`](passes/default-cases.md) | Drops a `case` that does what `default` does for the same value. |
| [`dispatch-copies`](passes/dispatch-copies.md) | Gives each path to a short block that ends in a computed `goto` a jump of its own. |
| [`early-returns`](passes/early-returns.md) | Returns right away instead of jumping to a block that only returns. |
| [`if-conversion`](passes/if-conversion.md) | Replaces a branch that chooses between two values with a `select`. |
| [`null-checks`](passes/null-checks.md) | Removes a test for null when the program has already read or written through the pointer. |
| [`switch-tree`](passes/switch-tree.md) | Splits a `switch` whose cases lie far apart. |
| [`switch-values`](passes/switch-values.md) | Replaces a `switch` that only picks a value. |
| [`tested-values`](passes/tested-values.md) | Uses what a comparison has just shown. |
| [`thread-branches`](passes/thread-branches.md) | Skips a test whose answer is known from an earlier branch. |

### Loops

| Pass | What it does |
| --- | --- |
| [`count-down`](passes/count-down.md) | Lets a counter that only the loop's test reads count down to zero. |
| [`delete-loops`](passes/delete-loops.md) | Removes a loop that has no effect. |
| [`falling-indexes`](passes/falling-indexes.md) | Lets an index such as `k - i` count down by itself. |
| [`fill-loops`](passes/fill-loops.md) | Replaces a loop that fills memory with one byte by a call of `memset`, and one that copies to an object of its own by a call of `memcpy`. |
| [`group-invariants`](passes/group-invariants.md) | Adds up the parts of a sum that a loop doesn't change by themselves. |
| [`guard-loops`](passes/guard-loops.md) | Makes a loop's first test in front of the loop as well. |
| [`hoist-loop-addresses`](passes/hoist-loop-addresses.md) | Adds a pointer and an index once in front of a loop when the loop changes neither. |
| [`hoist-loop-constants`](passes/hoist-loop-constants.md) | Computes a loop's constants once in front of it. |
| [`hoist-loop-loads`](passes/hoist-loop-loads.md) | Loads a value once in front of a loop when nothing in the loop can change it. |
| [`hoist-loop-values`](passes/hoist-loop-values.md) | Computes a value once in front of a loop when the loop computes the same value every round. |
| [`hoist-small-constants`](passes/hoist-small-constants.md) | Makes a small number once in front of a loop where it costs an instruction each time. |
| [`induction-offsets`](passes/induction-offsets.md) | Counts in bytes instead of in elements when a loop uses its counter to index with. |
| [`loop-bases`](passes/loop-bases.md) | Adds the part of an index that a loop doesn't change to the address in front of the loop. |
| [`loop-carried-loads`](passes/loop-carried-loads.md) | Keeps in a register what one round of a loop stores and the next one loads. |
| [`loop-entry-fold`](passes/loop-entry-fold.md) | Goes past a loop whose test already fails on entry. |
| [`loop-states`](passes/loop-states.md) | Makes two loops of one that keeps a flag, so that neither has to test it. |
| [`pointer-inductions`](passes/pointer-inductions.md) | Counts with one counter in a loop that moves several pointers along. |
| [`rotate-loops`](passes/rotate-loops.md) | Puts a loop's test at its end, behind a first test in front of the loop. |
| [`scaled-tests`](passes/scaled-tests.md) | Changes a loop's test of a multiple of its counter into a test of the counter. |
| [`separate-loops`](passes/separate-loops.md) | Tells two loops apart when both go back to the same block. |
| [`sink-loop-stores`](passes/sink-loop-stores.md) | Keeps a variable in a register while a loop runs, and stores it once when the loop ends. |
| [`sorted-table`](passes/sorted-table.md) | Turns a loop that searches a sorted constant table into a binary search without branches. |
| [`steady-parameters`](passes/steady-parameters.md) | Finds loop variables that every round leaves with the value they had, and makes them constants. |
| [`step-compare`](passes/step-compare.md) | Compares a counter after its step instead of before. |
| [`strided-indexes`](passes/strided-indexes.md) | Gives `i * stride` a counter of its own that grows by `stride` each round. |
| [`unroll`](passes/unroll.md) | Writes out every round of a short loop that runs a fixed number of times. |
| [`unroll-branches`](passes/unroll-branches.md) | Writes out every round of a short loop that branches or calls inside. |
| [`unroll-counted`](passes/unroll-counted.md) | Runs 2, 4 or 8 rounds of a small loop at a time. |
| [`unroll-left`](passes/unroll-left.md) | Writes out every round of a loop of 9 to 16 rounds that [`vectorize`](passes/vectorize.md) had the chance to take and didn't. |
| [`unroll-two`](passes/unroll-two.md) | Runs a small vector loop's body twice each round when the number of rounds is even and known. |
| [`widen-counters`](passes/widen-counters.md) | Counts in 64 bits when a loop extends its `int` counter to 64 bits each round to index with it. |

### Vectors

| Pass | What it does |
| --- | --- |
| [`copied-fields`](passes/copied-fields.md) | Loads and stores the fields of a small struct one by one, in a loop that copies the whole struct at once. |
| [`lane-division`](passes/lane-division.md) | Divides the eight 16-bit elements of a vector by a constant with a multiplication. |
| [`lane-moves`](passes/lane-moves.md) | Makes one shuffle of a vector that's put together from another vector's elements. |
| [`search-loops`](passes/search-loops.md) | Compares two vectors of elements a round in a loop that looks for the first match. |
| [`slp`](passes/slp.md) | Computes things that straight code does several times over in the lanes of one vector. |
| [`vector-constants`](passes/vector-constants.md) | Makes one constant of a vector that's filled in from constants piece by piece. |
| [`vector-elements`](passes/vector-elements.md) | Builds a vector from its elements in registers. |
| [`vector-scalars`](passes/vector-scalars.md) | Loads a number that's on its way into a vector straight into a vector register. |
| [`vectorize`](passes/vectorize.md) | Makes a loop work on several elements at a time. |
| [`vectorize-rest`](passes/vectorize-rest.md) | Handles the bytes that a vector loop leaves over four at a time, instead of one at a time. |
| [`wasm-operators`](passes/wasm-operators.md) | Simplifies WebAssembly's own vector instructions. |
| [`wide-stores`](passes/wide-stores.md) | Makes one 32-byte store of two 16-byte stores of the same vector in a loop. |
| [`x86-operators`](passes/x86-operators.md) | Simplifies x86-64's own vector instructions, the ones that intrinsics such as `_mm_min_ps` stand for. |
| [`x86-vector-elements`](passes/x86-vector-elements.md) | Does what [`vector-elements`](passes/vector-elements.md) does, for the 256-bit and 512-bit vectors of AVX2 and AVX-512. |

### Addresses

| Pass | What it does |
| --- | --- |
| [`address-clone`](passes/address-clone.md) | Gives each load and store an address computation of its own when several share a pointer plus a constant. |
| [`address-offsets`](passes/address-offsets.md) | Takes the constant out of an index and adds it to the address instead, where it costs nothing. |
| [`address-sink`](passes/address-sink.md) | Moves the computation of an address to right before the load or store that uses it. |
| [`increment-sink`](passes/increment-sink.md) | Moves the addition in `p++` behind the last use of the old `p`. |
| [`integer-addresses`](passes/integer-addresses.md) | Turns an address that was computed as an integer back into a pointer plus an offset. |
| [`row-offsets`](passes/row-offsets.md) | Moves the constant in an address behind the index, where x86-64 can make it part of the instruction. |
| [`scaled-indexes`](passes/scaled-indexes.md) | Scales an index inside each address that uses it. |
| [`shared-bases`](passes/shared-bases.md) | Adds a base and an index once for several loads and stores that are close together. |

### Calls

| Pass | What it does |
| --- | --- |
| [`const-calls`](passes/const-calls.md) | Makes a call once when its result depends on nothing but its arguments. |
| [`inline-found`](passes/inline-found.md) | Inlines a call when an earlier pass has found out which function it calls. |
| [`math-calls`](passes/math-calls.md) | Computes `sqrt`, `fmin`, `fmax`, `fabs` and `abs` in place of calling the C library. |
| [`memory-calls`](passes/memory-calls.md) | Copies or clears a few bytes in place of calling `memcpy`, `memmove` or `memset`. |
| [`tail-recursion`](passes/tail-recursion.md) | Turns a function's call to itself into a jump to its start, when the function does nothing more after the call. |

### Cleanup

| Pass | What it does |
| --- | --- |
| [`canon`](passes/canon.md) | Puts a function in canonical form: the blocks in the order that control reaches them, the values numbered in that order, and no block that nothing jumps to. |
| [`compact`](passes/compact.md) | Renumbers the values after other passes have removed instructions. |
| [`dead-params`](passes/dead-params.md) | Removes a block parameter that nothing reads, together with the values that every jump passes to it. |
| [`dead-values`](passes/dead-values.md) | Removes the instructions whose results nothing reads any more, once the other passes are done. |
| [`join-blocks`](passes/join-blocks.md) | Makes one block of two when the first always goes to the second and nothing else does. |
| [`merge-blocks`](passes/merge-blocks.md) | Makes one block of several that do the same thing and end the same way. |
| [`place-blocks`](passes/place-blocks.md) | Places a block where it runs when an earlier pass has left it behind all others. |
| [`trivial`](passes/trivial.md) | Removes a block parameter that always gets the same value. |

## The order of the passes { #order }

A pass can run several times, because one pass often makes work for another. Each place in the pipeline has a name of its own, and `-fvir-passes=` and `-fvir-dump-after=` take those names.

A place marked "if needed" runs only when a pass right in front of it changed the function. "x86-64" and "WebAssembly" mark the places that run for that architecture alone; the ones for WebAssembly need `-msimd128`.

| Place | Pass | `-O0` | `-O1`, `-Og` | `-O2`, `-O3`, `-Ofast` | `-Os` | `-Oz` | Condition |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `canon` | [`canon`](passes/canon.md) | yes | yes | yes | yes | yes |  |
| `x86-population` | [`x86-population`](passes/x86-population.md) | yes | yes | yes | yes | yes | x86-64 |
| `arm64-asm` | [`arm64-asm`](passes/arm64-asm.md) |  | yes | yes | yes | yes | arm64 |
| `tail-recursion` | [`tail-recursion`](passes/tail-recursion.md) |  | yes | yes | yes | yes |  |
| `default-cases` | [`default-cases`](passes/default-cases.md) |  | yes | yes | yes | yes |  |
| `memory-calls` | [`memory-calls`](passes/memory-calls.md) |  | yes | yes | yes | yes |  |
| `promote` | [`promote`](passes/promote.md) |  | yes | yes | yes | yes |  |
| `trivial-promoted` | [`trivial`](passes/trivial.md) |  | yes | yes | yes | yes | if needed |
| `math-calls` | [`math-calls`](passes/math-calls.md) | yes | yes | yes | yes | yes |  |
| `slot-forwarding` | [`slot-forwarding`](passes/slot-forwarding.md) | yes | yes | yes | yes | yes |  |
| `dead-stores` | [`dead-stores`](passes/dead-stores.md) | yes | yes | yes | yes | yes |  |
| `fold-constants` | [`fold-constants`](passes/fold-constants.md) | yes | yes |  |  |  |  |
| `address-sink` | [`address-sink`](passes/address-sink.md) | yes | yes |  |  |  | x86-64 |
| `unused-allocations` | [`unused-allocations`](passes/unused-allocations.md) |  | yes | yes | yes | yes |  |
| `delete-loops` | [`delete-loops`](passes/delete-loops.md) |  | yes | yes | yes | yes |  |
| `unroll` | [`unroll`](passes/unroll.md) |  | yes | yes | yes | yes |  |
| `unroll-branches` | [`unroll-branches`](passes/unroll-branches.md) |  | yes | yes | yes | yes |  |
| `simplify-peeled` | [`simplify`](passes/simplify.md) |  | yes | yes | yes | yes | if needed |
| `loop-entry-fold` | [`loop-entry-fold`](passes/loop-entry-fold.md) |  | yes | yes | yes | yes |  |
| `integer-addresses` | [`integer-addresses`](passes/integer-addresses.md) |  | yes | yes | yes | yes |  |
| `simplify` | [`simplify`](passes/simplify.md) |  | yes | yes | yes | yes |  |
| `scaled-tests` | [`scaled-tests`](passes/scaled-tests.md) |  | yes | yes | yes | yes |  |
| `tested-values` | [`tested-values`](passes/tested-values.md) |  | yes | yes | yes | yes |  |
| `unroll-branches-again` | [`unroll-branches`](passes/unroll-branches.md) |  | yes | yes | yes | yes |  |
| `simplify-branches` | [`simplify`](passes/simplify.md) |  | yes | yes | yes | yes | if needed |
| `assumptions` | [`assumptions`](passes/assumptions.md) |  | yes | yes | yes | yes |  |
| `memory-calls-again` | [`memory-calls`](passes/memory-calls.md) |  | yes | yes | yes | yes |  |
| `join-blocks-inlined` | [`join-blocks`](passes/join-blocks.md) |  | yes | yes | yes | yes |  |
| `slots-around-calls` | [`slots-around-calls`](passes/slots-around-calls.md) |  | yes | yes |  |  |  |
| `promote-simplified` | [`promote`](passes/promote.md) |  | yes | yes | yes | yes |  |
| `aggregate-copy` | [`aggregate-copy`](passes/aggregate-copy.md) |  |  | yes | yes | yes |  |
| `vector-constants` | [`vector-constants`](passes/vector-constants.md) |  | yes | yes | yes | yes | x86-64, arm64, and WebAssembly |
| `vector-elements` | [`vector-elements`](passes/vector-elements.md) |  |  | yes | yes | yes |  |
| `x86-vector-elements-below-o2` | [`x86-vector-elements`](passes/x86-vector-elements.md) | yes | yes |  |  |  | x86-64 |
| `x86-vector-elements` | [`x86-vector-elements`](passes/x86-vector-elements.md) |  |  | yes | yes | yes | x86-64 |
| `slot-address-loads` | [`slot-address-loads`](passes/slot-address-loads.md) |  | yes | yes | yes | yes |  |
| `overwritten-stores-early` | [`overwritten-stores`](passes/overwritten-stores.md) |  | yes | yes | yes | yes |  |
| `merge-slot-stores` | [`merge-slot-stores`](passes/merge-slot-stores.md) |  | yes | yes | yes | yes |  |
| `inline-found` | [`inline-found`](passes/inline-found.md) |  | yes | yes | yes | yes |  |
| `lane-moves` | [`lane-moves`](passes/lane-moves.md) |  | yes | yes | yes | yes | x86-64, arm64, and WebAssembly |
| `promote-again` | [`promote`](passes/promote.md) |  | yes | yes | yes | yes |  |
| `float-parameters` | [`float-parameters`](passes/float-parameters.md) |  | yes | yes | yes | yes |  |
| `trivial-again` | [`trivial`](passes/trivial.md) |  | yes | yes | yes | yes | if needed |
| `const-calls` | [`const-calls`](passes/const-calls.md) |  | yes | yes | yes | yes |  |
| `simplify-again` | [`simplify`](passes/simplify.md) |  | yes | yes | yes | yes | if needed |
| `byte-order` | [`byte-order`](passes/byte-order.md) |  | yes | yes | yes | yes |  |
| `tail-recursion-again` | [`tail-recursion`](passes/tail-recursion.md) |  | yes | yes | yes | yes |  |
| `trivial-recursion` | [`trivial`](passes/trivial.md) |  | yes | yes | yes | yes | if needed |
| `constant-questions` | [`constant-questions`](passes/constant-questions.md) | yes | yes | yes | yes | yes |  |
| `simplify-answered` | [`simplify`](passes/simplify.md) |  | yes | yes | yes | yes | if needed |
| `promote-answered` | [`promote`](passes/promote.md) |  | yes | yes | yes | yes | if needed |
| `memory-calls-answered` | [`memory-calls`](passes/memory-calls.md) |  | yes | yes | yes | yes | if needed |
| `dead-branches` | [`dead-branches`](passes/dead-branches.md) |  | yes | yes | yes | yes |  |
| `fill-loops` | [`fill-loops`](passes/fill-loops.md) |  | yes | yes | yes | yes |  |
| `delete-loops-again` | [`delete-loops`](passes/delete-loops.md) |  | yes | yes | yes | yes |  |
| `simplify-emptied` | [`simplify`](passes/simplify.md) |  | yes | yes | yes | yes | if needed |
| `unused-allocations-again` | [`unused-allocations`](passes/unused-allocations.md) |  | yes | yes | yes | yes |  |
| `vector-constants-again` | [`vector-constants`](passes/vector-constants.md) |  | yes | yes | yes | yes | x86-64, arm64, and WebAssembly |
| `dead-stores-again` | [`dead-stores`](passes/dead-stores.md) |  | yes | yes | yes | yes |  |
| `null-checks` | [`null-checks`](passes/null-checks.md) |  | yes | yes | yes | yes |  |
| `narrow-parameters` | [`narrow-parameters`](passes/narrow-parameters.md) |  | yes | yes | yes | yes |  |
| `simplify-narrowed` | [`simplify`](passes/simplify.md) |  | yes | yes | yes | yes | if needed |
| `switch-values` | [`switch-values`](passes/switch-values.md) |  | yes | yes | yes | yes |  |
| `loop-states` | [`loop-states`](passes/loop-states.md) |  |  | yes |  |  |  |
| `simplify-states` | [`simplify`](passes/simplify.md) |  |  | yes |  |  | if needed |
| `thread-branches` | [`thread-branches`](passes/thread-branches.md) |  | yes | yes | yes | yes |  |
| `condition-merge` | [`condition-merge`](passes/condition-merge.md) |  | yes | yes | yes | yes |  |
| `unread-stores` | [`unread-stores`](passes/unread-stores.md) |  | yes | yes | yes | yes |  |
| `redundant-extensions-early` | [`redundant-extensions`](passes/redundant-extensions.md) |  | yes | yes | yes | yes | arm64 |
| `if-conversion` | [`if-conversion`](passes/if-conversion.md) |  | yes | yes | yes | yes |  |
| `unroll-converted` | [`unroll`](passes/unroll.md) |  | yes | yes | yes | yes |  |
| `simplify-unrolled` | [`simplify`](passes/simplify.md) |  | yes | yes | yes | yes | if needed |
| `unroll-folded` | [`unroll`](passes/unroll.md) |  | yes | yes | yes | yes | if needed |
| `simplify-folded` | [`simplify`](passes/simplify.md) |  | yes | yes | yes | yes | if needed |
| `constant-division` | [`constant-division`](passes/constant-division.md) |  | yes | yes | yes | yes |  |
| `sorted-table` | [`sorted-table`](passes/sorted-table.md) |  |  | yes | yes | yes |  |
| `demanded-bytes-summed` | [`demanded-bytes`](passes/demanded-bytes.md) |  |  | yes | yes | yes |  |
| `copied-fields` | [`copied-fields`](passes/copied-fields.md) |  |  | yes | yes | yes |  |
| `vectorize` | [`vectorize`](passes/vectorize.md) |  |  | yes | yes |  |  |
| `vectorize-rest` | [`vectorize-rest`](passes/vectorize-rest.md) |  |  | yes | yes |  | if needed |
| `simplify-vectorized` | [`simplify`](passes/simplify.md) |  |  | yes | yes |  | if needed |
| `search-loops` | [`search-loops`](passes/search-loops.md) |  |  | yes | yes |  |  |
| `unroll-left` | [`unroll-left`](passes/unroll-left.md) |  |  | yes |  |  |  |
| `simplify-left` | [`simplify`](passes/simplify.md) |  |  | yes |  |  | if needed |
| `hoist-loop-constants` | [`hoist-loop-constants`](passes/hoist-loop-constants.md) |  | yes | yes | yes | yes |  |
| `dead-params` | [`dead-params`](passes/dead-params.md) |  | yes | yes | yes | yes |  |
| `join-blocks` | [`join-blocks`](passes/join-blocks.md) |  | yes | yes | yes | yes |  |
| `lane-moves-late` | [`lane-moves`](passes/lane-moves.md) |  | yes | yes | yes | yes | x86-64, arm64, and WebAssembly |
| `simplify-moved` | [`simplify`](passes/simplify.md) |  | yes | yes | yes | yes | if needed |
| `dead-stores-moved` | [`dead-stores`](passes/dead-stores.md) |  | yes | yes | yes | yes |  |
| `vector-scalars` | [`vector-scalars`](passes/vector-scalars.md) |  | yes | yes | yes | yes |  |
| `float-extremes` | [`float-extremes`](passes/float-extremes.md) |  |  | yes | yes | yes | x86-64 |
| `byte-loads` | [`byte-loads`](passes/byte-loads.md) |  | yes | yes | yes | yes |  |
| `wide-logic` | [`wide-logic`](passes/wide-logic.md) |  | yes | yes | yes | yes |  |
| `merge-stores` | [`merge-stores`](passes/merge-stores.md) |  | yes | yes | yes | yes |  |
| `overwritten-stores` | [`overwritten-stores`](passes/overwritten-stores.md) |  | yes | yes | yes | yes |  |
| `factor-sums` | [`factor-sums`](passes/factor-sums.md) |  | yes | yes | yes | yes |  |
| `simplify-factored` | [`simplify`](passes/simplify.md) |  | yes | yes | yes | yes | if needed |
| `slp` | [`slp`](passes/slp.md) |  |  | yes | yes | yes | x86-64, arm64 |
| `pair-stores` | [`pair-stores`](passes/pair-stores.md) |  | yes | yes | yes | yes |  |
| `x86-operators` | [`x86-operators`](passes/x86-operators.md) |  | yes | yes | yes | yes | x86-64 |
| `wasm-operators` | [`wasm-operators`](passes/wasm-operators.md) |  | yes | yes | yes | yes | WebAssembly |
| `lane-moves-joined` | [`lane-moves`](passes/lane-moves.md) |  | yes | yes | yes | yes | if needed, x86-64, arm64 |
| `lane-division` | [`lane-division`](passes/lane-division.md) |  | yes | yes | yes | yes | x86-64 |
| `address-clone` | [`address-clone`](passes/address-clone.md) |  | yes | yes | yes | yes | x86-64 |
| `row-offsets` | [`row-offsets`](passes/row-offsets.md) |  | yes | yes | yes | yes | x86-64 |
| `address-offsets` | [`address-offsets`](passes/address-offsets.md) |  | yes | yes | yes | yes | x86-64 |
| `carry-placement` | [`carry-placement`](passes/carry-placement.md) |  | yes | yes | yes | yes |  |
| `separate-loops` | [`separate-loops`](passes/separate-loops.md) |  | yes | yes | yes | yes |  |
| `guard-loops` | [`guard-loops`](passes/guard-loops.md) |  | yes | yes | yes | yes |  |
| `hoist-loop-loads-early` | [`hoist-loop-loads`](passes/hoist-loop-loads.md) |  | yes | yes | yes | yes |  |
| `group-invariants` | [`group-invariants`](passes/group-invariants.md) |  | yes | yes | yes | yes |  |
| `hoist-loop-values` | [`hoist-loop-values`](passes/hoist-loop-values.md) |  | yes | yes | yes | yes |  |
| `sink-loop-stores` | [`sink-loop-stores`](passes/sink-loop-stores.md) |  | yes | yes | yes | yes |  |
| `promote-sunk` | [`promote`](passes/promote.md) |  | yes | yes | yes | yes | if needed |
| `trivial-sunk` | [`trivial`](passes/trivial.md) |  | yes | yes | yes | yes | if needed |
| `if-conversion-sunk` | [`if-conversion`](passes/if-conversion.md) |  | yes | yes | yes | yes | if needed |
| `simplify-sunk` | [`simplify`](passes/simplify.md) |  | yes | yes | yes | yes | if needed |
| `steady-parameters` | [`steady-parameters`](passes/steady-parameters.md) |  | yes | yes | yes | yes |  |
| `simplify-steady` | [`simplify`](passes/simplify.md) |  | yes | yes | yes | yes | if needed |
| `delete-loops-hoisted` | [`delete-loops`](passes/delete-loops.md) |  | yes | yes | yes | yes |  |
| `simplify-hoisted` | [`simplify`](passes/simplify.md) |  | yes | yes | yes | yes | if needed |
| `wide-stores` | [`wide-stores`](passes/wide-stores.md) |  | yes | yes | yes | yes | x86-64 |
| `pointer-inductions` | [`pointer-inductions`](passes/pointer-inductions.md) |  | yes | yes | yes | yes |  |
| `loop-bases` | [`loop-bases`](passes/loop-bases.md) |  | yes | yes | yes | yes |  |
| `induction-offsets` | [`induction-offsets`](passes/induction-offsets.md) |  | yes | yes | yes | yes |  |
| `dead-params-again` | [`dead-params`](passes/dead-params.md) |  | yes | yes | yes | yes | if needed |
| `widen-counters` | [`widen-counters`](passes/widen-counters.md) |  | yes | yes | yes | yes | x86-64, arm64 |
| `common-values` | [`common-values`](passes/common-values.md) |  | yes | yes | yes | yes | x86-64, arm64 |
| `unroll-two` | [`unroll-two`](passes/unroll-two.md) |  |  | yes | yes | yes |  |
| `unroll-counted` | [`unroll-counted`](passes/unroll-counted.md) |  |  | yes |  |  |  |
| `simplify-counted` | [`simplify`](passes/simplify.md) |  |  | yes |  |  | if needed |
| `address-offsets-unrolled` | [`address-offsets`](passes/address-offsets.md) |  |  | yes |  |  | if needed, x86-64 |
| `hoist-loop-constants-again` | [`hoist-loop-constants`](passes/hoist-loop-constants.md) |  | yes | yes | yes | yes |  |
| `hoist-loop-addresses` | [`hoist-loop-addresses`](passes/hoist-loop-addresses.md) |  | yes | yes | yes | yes |  |
| `hoist-loop-loads` | [`hoist-loop-loads`](passes/hoist-loop-loads.md) |  | yes | yes | yes | yes |  |
| `rotate-loops` | [`rotate-loops`](passes/rotate-loops.md) |  | yes | yes | yes | yes |  |
| `hoist-loop-loads-rotated` | [`hoist-loop-loads`](passes/hoist-loop-loads.md) |  | yes | yes | yes | yes | if needed |
| `hoist-loop-values-again` | [`hoist-loop-values`](passes/hoist-loop-values.md) |  | yes | yes | yes | yes |  |
| `falling-indexes` | [`falling-indexes`](passes/falling-indexes.md) |  | yes | yes | yes | yes | x86-64 |
| `loop-carried-loads` | [`loop-carried-loads`](passes/loop-carried-loads.md) |  | yes | yes | yes | yes |  |
| `address-clone-unrolled` | [`address-clone`](passes/address-clone.md) |  |  | yes | yes | yes | x86-64 |
| `shared-bases` | [`shared-bases`](passes/shared-bases.md) |  | yes | yes | yes | yes | arm64 |
| `joined-loads` | [`joined-loads`](passes/joined-loads.md) |  | yes | yes | yes | yes |  |
| `trivial-joined` | [`trivial`](passes/trivial.md) |  | yes | yes | yes | yes | if needed |
| `strided-indexes` | [`strided-indexes`](passes/strided-indexes.md) |  | yes | yes | yes | yes |  |
| `count-down` | [`count-down`](passes/count-down.md) |  | yes | yes | yes | yes |  |
| `address-sink-late` | [`address-sink`](passes/address-sink.md) |  | yes |  |  |  | x86-64 |
| `address-sink-indexes` | [`address-sink`](passes/address-sink.md) |  | yes | yes | yes | yes | arm64 |
| `step-compare` | [`step-compare`](passes/step-compare.md) |  | yes | yes | yes | yes |  |
| `increment-sink` | [`increment-sink`](passes/increment-sink.md) |  | yes | yes | yes | yes |  |
| `float-extremes-below` | [`float-extremes`](passes/float-extremes.md) | yes | yes |  |  |  | x86-64 |
| `branch-sink` | [`branch-sink`](passes/branch-sink.md) |  | yes | yes | yes | yes |  |
| `load-sink` | [`load-sink`](passes/load-sink.md) |  | yes | yes | yes | yes | x86-64 |
| `rotate-form` | [`rotate-form`](passes/rotate-form.md) |  | yes | yes | yes | yes | x86-64 |
| `fused-chains` | [`fused-chains`](passes/fused-chains.md) |  | yes | yes | yes | yes | x86-64 |
| `multiply-steps` | [`multiply-steps`](passes/multiply-steps.md) |  | yes | yes | yes |  | x86-64 |
| `scaled-indexes` | [`scaled-indexes`](passes/scaled-indexes.md) |  | yes | yes | yes | yes | x86-64 |
| `wide-products` | [`wide-products`](passes/wide-products.md) |  | yes | yes | yes | yes | x86-64 |
| `shift-counts` | [`shift-counts`](passes/shift-counts.md) |  | yes | yes | yes | yes |  |
| `bit-tests` | [`bit-tests`](passes/bit-tests.md) |  | yes | yes | yes | yes | arm64 |
| `chosen-operands` | [`chosen-operands`](passes/chosen-operands.md) |  | yes | yes | yes | yes | arm64 |
| `sum-order` | [`sum-order`](passes/sum-order.md) |  | yes | yes | yes | yes |  |
| `carry-chains` | [`carry-chains`](passes/carry-chains.md) |  | yes | yes | yes | yes | x86-64, arm64 |
| `hoist-small-constants` | [`hoist-small-constants`](passes/hoist-small-constants.md) |  | yes | yes | yes | yes | arm64 |
| `shared-constants` | [`shared-constants`](passes/shared-constants.md) |  | yes | yes | yes | yes |  |
| `compact` | [`compact`](passes/compact.md) |  |  |  |  |  | only with `-fvir-passes=+compact` |
| `redundant-extensions` | [`redundant-extensions`](passes/redundant-extensions.md) |  | yes | yes | yes | yes |  |
| `demanded-bytes` | [`demanded-bytes`](passes/demanded-bytes.md) |  | yes | yes | yes | yes |  |
| `dead-values` | [`dead-values`](passes/dead-values.md) |  | yes | yes | yes | yes |  |
| `switch-tree` | [`switch-tree`](passes/switch-tree.md) | yes | yes | yes | yes | yes |  |
| `merge-blocks` | [`merge-blocks`](passes/merge-blocks.md) |  | yes | yes | yes | yes |  |
| `early-returns` | [`early-returns`](passes/early-returns.md) |  | yes | yes | yes | yes |  |
| `dispatch-copies` | [`dispatch-copies`](passes/dispatch-copies.md) |  |  | yes |  |  |  |
| `place-blocks` | [`place-blocks`](passes/place-blocks.md) |  | yes | yes | yes | yes |  |
| `cold-blocks` | [`cold-blocks`](passes/cold-blocks.md) |  | yes | yes | yes | yes |  |

The table comes from [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp), where each pass has its row.
