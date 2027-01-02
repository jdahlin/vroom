# Vectors

A vector holds several numbers, its lanes, and an instruction works on all of them at once. Vectors come from the [`vectorize`](../../passes/vectorize.md) and [`slp`](../../passes/slp.md) passes, and from vector types and intrinsics in your code.

In the examples, `vi` and `vj` are `i32x4` values, `vf` and `vg` are `f32x4`, `vw` and `vz` are `i16x8`, `va` is an `i32`, `vr` is an `f32`, `vx` is an `f64`, and `vp` is a pointer.

## Ordinary instructions on vectors

Many instructions also take vectors, and do the same thing in each lane:

| Type | Instructions |
|---|---|
| All 128-bit types | [`load`](memory.md#load), [`store`](memory.md#store), [`select`](comparison.md#select), [`bitcast`](conversions.md#bitcast) |
| `f32x4`, `f64x2` | `fadd`, `fsub`, `fmul`, `fdiv`, `fneg`, `fabs`, `fsqrt`, `fround`, `fma`, `fmin`, `fmax` |
| `i32x4`, `i64x2` | `add`, `sub`, `and`, `or`, `xor`, `neg`, `not`, `shl`, `lshr`, `ashr` |
| `i32x4` | `mul` |
| `i16x8` | `add`, `sub`, `mul`, `udiv`, `umulhi`, `and`, `or`, `xor`, `lshr` |

Integer lanes wrap around. `nsw` and `nuw` mean nothing on a vector. A shift moves each lane by the same constant. x86-64 can't do `ashr` on `i64x2`.

`i64x4` and `i64x8` can be loaded, stored, and passed to blocks. For the rest, they need an [instruction of the target](targets.md).

## vsplat

```text
RESULT = vsplat A
```

Puts one number in every lane. For `i16x8`, it's the low half of an `i32`.

```rust
v1:i32x4 = vsplat 7:i32
v2:f32x4 = vsplat vr
```

## vseries

```text
RESULT = vseries
```

The numbers 0, 1, 2, and so on, one in each lane of an `i32x4` or `i64x2`.

```rust
v1:i32x4 = vseries
```

## vconst

```text
RESULT = vconst WORD, ...
```

A constant vector, given as 32-bit words with the lowest first: 4, 8, or 16 of them. It's for x86-64 and for WebAssembly with SIMD. The [`vector-constants`](../../passes/vector-constants.md) pass makes it.

```rust
v1:i32x4 = vconst 1, 2, 4, 8
```

## vinsert

```text
RESULT = vinsert VECTOR, VALUE, LANE
```

The same vector with one lane replaced. The lane is a constant.

```rust
v1:i32x4 = vinsert vi, va, 2
```

## vextract

```text
RESULT = vextract VECTOR, LANE
```

The number in one lane.

```rust
v1:i32 = vextract vi, 0
```

## vicmp and vfcmp

```text
RESULT = vicmp.CONDITION A, B
RESULT = vfcmp.CONDITION A, B
```

Compare lane by lane, with the conditions of [`icmp`](comparison.md#icmp) and [`fcmp`](comparison.md#fcmp). The result is a mask: a vector of integers with lanes of the same width, where all bits are 1 if the comparison is true, and 0 if not.

```rust
v1:i32x4 = vicmp.slt vi, vj
v2:i32x4 = vfcmp.olt vf, vg
```

## vbitsel

```text
RESULT = vbitsel MASK, A, B
```

Takes each bit from `A` where the mask has a 1, and from `B` where it has a 0. With a mask from a comparison, it chooses whole lanes. This example is the larger number in each lane:

```rust
v1:i32x4 = vicmp.sgt vi, vj
v2:i32x4 = vbitsel v1, vi, vj
```

## vrev

```text
RESULT = vrev A
```

The lanes in reverse order.

```rust
v1:i32x4 = vrev vi
```

## vreduce

```text
RESULT = vreduce A
```

The sum of all lanes of an `i32x4` or `i64x2`.

```rust
v1:i32 = vreduce vi
```

## vshuffle

```text
RESULT = vshuffle A, B, N0, N1, ..., N15
```

Builds a vector byte by byte. Each of the 16 numbers says where a byte comes from: 0 to 15 is a byte of `A`, 16 to 31 a byte of `B`, and 32 is a zero. It's for x86-64 and for WebAssembly with SIMD, and x86-64 supports only patterns for which it has an instruction. The [`lane-moves`](../../passes/lane-moves.md) pass makes it.

```rust
v1:i32x4 = vshuffle vi, vj, 0, 1, 2, 3, 16, 17, 18, 19, 4, 5, 6, 7, 20, 21, 22, 23
```

This interleaves the two low lanes of each vector.

## vjoin and vhalf

```text
RESULT = vjoin LOW, HIGH
RESULT = vhalf VECTOR, HALF
```

`vjoin` puts two vectors together to one of twice the size. `vhalf` takes a vector apart again: 0 is the low half, and 1 the high one. Both are for x86-64.

```rust
v1:i64x4 = vjoin vi, vj
v2:i32x4 = vhalf v1, 1
```

## vs2f and vf2s

```text
RESULT = vs2f A
RESULT:i32x4 = vf2s A
```

`vs2f` turns signed integers into floating-point numbers of the same width. `vf2s` turns an `f32x4` into integers, rounded toward 0. As for [`f2s`](conversions.md#f2s-and-f2u), a NaN or a number that doesn't fit is undefined.

```rust
v1:f32x4 = vs2f vi
v2:i32x4 = vf2s vf
```

## vwiden and vnarrow

```text
RESULT:i16x8 = vwiden A
RESULT:f64 = vnarrow A
```

For arithmetic on pixels and other bytes. `vwiden` takes 8 bytes and makes each one a lane of 16 bits. `vnarrow` goes back: a lane below 0 becomes 0, and one over 255 becomes 255. The 8 bytes are in an `f64`, because that's the register they're in.

```rust
v1:i16x8 = vwiden vx
v2:f64 = vnarrow v1
```
