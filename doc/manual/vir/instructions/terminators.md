# Terminators

A terminator ends a block and says where to go next. Each block has exactly one.

In the examples, `va` and `vb` are `i32` and `vm` is an `i64`.

Exceptions and coroutines add [four more](exceptions.md), and [`longjmp`](system.md#longjmp) is a terminator too.

## br

```text
br BLOCK
br BLOCK(ARGUMENT, ...)
```

Goes to a block. It gives a value for each of the [block's parameters](../control-flow.md#block-parameters), and it's the only terminator that can.

`finite` marks the jump back in a loop that the language promises to end. Such a loop may be removed if it has no effect.

```rust
br b1(0, vm)
```

## brif

```text
brif CONDITION, BLOCK, BLOCK
```

Goes to the first block if the condition isn't 0, and otherwise to the second. The condition is an `i32` or `i64`.

`likely` says that the condition is usually true, and `unlikely` that it's usually false. The code generator places the more likely block right after this one.

```rust
v1:i32 = icmp.slt va, vb
brif v1, b1, b2 likely
```

## switch

```text
switch VALUE, DEFAULT [CASE: BLOCK, FIRST..LAST: BLOCK, ...]
```

Goes to the block for the value, or to the default block if there's none. A case can be a range, which includes both ends. The cases are in order as unsigned numbers and don't overlap.

```rust
switch va, b3 [0: b1, 1..5: b2]
```

The [`switch-tree`](../../passes/switch-tree.md) and [`switch-values`](../../passes/switch-values.md) passes turn small ones into comparisons or a table.

## ibr

```text
ibr ADDRESS [BLOCK, ...]
```

Goes to the address of a block. This is `goto *p` in GNU C. The list has every block with the flag `addr`, and to jump to anything else is undefined.

```rust
sig %s = (int) -> int
func @pick %s {
b0:
  v0:i64 = param 0.0
  v1:ptr = select v0, &b1, &b2
  ibr v1 [b1, b2]
b1 addr:
  ret 1:i64
b2 addr:
  ret 2:i64
}
```

## ret

```text
ret
ret VALUE, ...
```

Returns to the caller. There's one value for each part of the result in the [signature](../calls.md#results), and none for `none` and `sret`.

`byte` and `half` say that the caller reads only the lowest 1 or 2 bytes.

```rust
ret vm
```

## trap

```text
trap
```

Stops the program with an instruction that the processor refuses. Reaching it isn't undefined, so it's never removed.

`unreachable` changes that: it promises that the program never gets here. This is `__builtin_unreachable()`, or the end of a function that has to return a value. Passes then remove the way that leads here.

```rust
trap unreachable
```

## asmgoto

```text
asmgoto TEMPLATE outs(...) ins(...) -> BLOCK [LABEL, ...]
```

Inline assembly that can jump: `asm goto` in GNU C. It goes to the first block, or to one of the labels if the assembly jumps. The operands are those of [`asm`](calls.md#asm).

```rust
asm !0 "jmp $l" outs() ins("r") clobber("memory") labels 1
sig %s = (int) -> int
func @jump %s {
b0:
  v0:i64 = param 0.0
  asmgoto !0 outs() ins(0 v0) -> b1 [b2]
b1:
  ret v0
b2:
  ret 1:i64
}
```
