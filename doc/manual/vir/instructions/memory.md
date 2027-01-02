# Memory

VIR reads and writes memory only with these instructions, the [atomic operations](atomics.md), and calls. [Memory and pointers](../memory.md) explains which accesses are allowed.

In the examples, `va` is an `i32`, `vm` is an `i64`, and `vp` and `vq` are pointers.

## load

```text
RESULT = load.WIDTH ADDRESS
RESULT = load.WIDTHs ADDRESS
RESULT = load.WIDTHu ADDRESS
```

Reads 1, 2, 4, or 8 bytes. For an integer, `s` fills the rest of the result with the sign, and `u` with zeros. An `f32` has width 4, and `f64` and `ptr` have width 8. For a vector, the width is that of a lane, and the whole vector is read.

| After the address | Says |
|---|---|
| `align N` | The address is a multiple of `N` |
| `volatile` | The access happens [exactly as written](../memory.md#volatile) |
| `tag N` | Its [alias tag](../memory.md#alias-tags) |
| `zeros N` | The lowest `N` bits of the value are 0 |
| `bits N` | The value is less than 2 to the power of `N`. A `bool` has `bits 1` |

It's undefined if `align`, `zeros`, or `bits` isn't true.

```rust
v1:i32 = load.4u vp align 4 tag 3
v2:i64 = load.2s vp align 2
v3:f64 = load.8 vp align 8
v4:f32x4 = load.4 vp align 16
```

## store

```text
store.WIDTH ADDRESS, VALUE
```

Writes the lowest 1, 2, 4, or 8 bytes of a value, or a whole vector. It can have `align`, `volatile`, and `tag`, as `load` can.

```rust
store.1 vp, va
store.8 vp, vq align 8
```

## memcpy

```text
memcpy TO, FROM, SIZE
```

Copies a constant number of bytes. The ranges can be the same, but to copy between ranges that overlap in part is undefined. The first `align` is for `TO`, and the second for `FROM`. A `volatile` copy is done once, with accesses of any width.

```rust
memcpy vp, vq, 24 align 8 align 8
```

A call of `memcpy` with a size that isn't constant stays a call.

## memset

```text
memset TO, BYTE, SIZE
```

Fills a constant number of bytes with the low 8 bits of an `i32`.

```rust
memset vp, 0, 64 align 16
```

## ptradd

```text
RESULT:ptr = ptradd POINTER, OFFSET
```

Moves a pointer by a number of bytes, forward or back. The result belongs to the same object. To make a pointer that's outside the object is fine, as long as you don't use it for an access.

```rust
v1:i64 = mul vm, 4 nsw
v2:ptr = ptradd vp, v1
v3:i32 = load.4u v2 align 4
```

These three lines are `p[i]` for an array of `int`.

## psub

```text
RESULT:i64 = psub A, B
```

The distance from `B` to `A` in bytes.

```rust
v1:i64 = psub vp, vq
```

## tlsaddr

```text
RESULT:ptr = tlsaddr SYMBOL, MODEL
```

The address of this thread's copy of a `thread_local` variable. The model is how it's found:

| Model | Is |
|---|---|
| 0 | Local exec: the variable is in the program itself |
| 1 | Initial exec: the offset is loaded from a table |
| 2 | General dynamic: a function of the C library finds it |
| 3 | Darwin's, with a function for each variable |

```rust
v1:ptr = tlsaddr @counter, 0
```

## data

```text
RESULT:ptr = data WORD, ...
```

The address of a small constant table, which the instruction contains: 1 to 512 words of 32 bits. The table is aligned to 8 bytes, and nothing may write to it. The [`switch-values`](../../passes/switch-values.md) pass makes it.

```rust
v1:ptr = data 10, 20, 30, 40
```

## objsize

```text
RESULT:i64 = objsize ADDRESS, LEAST
```

How many bytes there are from the address to the end of its object, for `__builtin_object_size`. If it could be one of several objects, a `LEAST` of 1 asks for the smallest size and 0 for the largest. An unknown size is 0 for the smallest and -1 for the largest. The [`constant-questions`](../../passes/constant-questions.md) pass answers whatever is left after inlining.

```rust
v2:i64 = objsize v1, 0
```
