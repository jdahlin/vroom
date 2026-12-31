# Blocks and control flow

A function's code is in blocks. Nothing jumps into the middle of a block or leaves it halfway, so all control flow is between blocks.

```rust
sig %s = (int) -> int
func @count %s {
b0:
  v0:i64 = param 0.0
  br b1(0)
b1(v1:i64) loop:
  v2:i32 = icmp.slt v1, v0
  brif v2, b2, b3
b2:
  v3:i64 = add v1, 1 nsw
  br b1(v3)
b3:
  ret v1
}
```

The first block is the entry, and no other block can jump to it. The last instruction in each block is a [terminator](instructions/terminators.md). A block has exactly one.

## Block parameters

A block can take parameters, written like those of a function. Each `br` to it gives a value for each one. That's how a variable that changes in a loop looks in VIR:

<figure class="vd-figure">
--8<-- "doc/manual/diagrams/vir-control-flow.svg"
</figure>

Only `br` passes arguments. The targets of `brif`, `switch`, and the other terminators can't have parameters. Where a branch has to pass a value, there's a small block in between that contains only a `br`:

```rust
sig %s = (int) -> int
func @at_least_ten %s {
b0:
  v0:i64 = param 0.0
  v1:i32 = icmp.slt v0, 10
  brif v1, b1, b2
b1:
  br b3(10)
b2:
  br b3(v0)
b3(v2:i64):
  ret v2
}
```

This way, the moves that a jump needs always have a place: the end of the block with the `br`.

## Which values a block can use

An instruction can use a value if every way from the entry to that instruction goes past the value's definition. The definition is then said to dominate the use. In `at_least_ten`, `b3` can use `v0` and `v1` from `b0`. It couldn't use a value that's defined in `b1`, because you can also get there through `b2`. Such a value has to be passed as an argument.

Two kinds of instruction with a result also end a block, or can be left early: [`invoke`](instructions/exceptions.md#invoke) and [`asmgoto`](instructions/terminators.md#asmgoto). The result of an `invoke` can be used only on the way without an exception.

## Block flags

The flags are after the name and the parameters, in front of the colon:

| Flag | Meaning |
|---|---|
| `loop` | The block is the start of a loop |
| `cold` | The block seldom runs, so it's placed away from the others |
| `addr` | An [`ibr`](instructions/terminators.md#ibr) can jump here. The block has no parameters |
| `lpad` | The block is a [landing pad](instructions/exceptions.md#landingpad) for exceptions |
| `short` | The loop runs only a few times, so unrolling it isn't worthwhile |
| `widerest` | The loop does what's left over from a loop on wide vectors |

## The order of blocks

After each pass, a function is in what's called canonical form:

- Each block can be reached from the entry.
- A block comes after the block that dominates it.
- There are no `nop` instructions.
- Each constant is there once, and is used.

A pass can therefore read a function once from top to bottom, and has seen each value before its uses, apart from what a loop passes back to its start.

## Loops without an end

A loop may run forever, even if it does nothing. A pass can't remove it. In C++, some loops are promised to end. The builder marks their jump back with `finite`, and [`delete-loops`](../passes/delete-loops.md) removes such a loop if it has no effect.
