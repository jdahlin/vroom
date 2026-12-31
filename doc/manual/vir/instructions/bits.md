# Bits and shifts

These instructions treat `i32` and `i64` as patterns of bits.

Where a line has only constants, the comment is its result.

## and, or, and xor

```text
RESULT = and A, B
RESULT = or A, B
RESULT = xor A, B
```

Each bit of the result comes from the same bit of the operands. Also for vectors of integers.

```rust
v1:i32 = and 12, 10    ; gives 8
v2:i32 = or 12, 10     ; gives 14
v3:i32 = xor 12, 10    ; gives 6
```

## not

```text
RESULT = not A
```

Every bit flipped. Also for `i32x4` and `i64x2`.

```rust
v1:i32 = not 0    ; gives -1
```

## shl

```text
RESULT = shl A, COUNT
```

Shifts left and fills with zeros. Only the low 5 bits of the count matter for `i32`, and the low 6 for `i64`, so a shift by 33 of an `i32` is a shift by 1. The count can be an `i32` or an `i64`, whatever the type of `A`.

`nsw` and `nuw` promise that the result doesn't overflow. For `i32x4` and `i64x2`, the count is a constant that applies to each lane.

```rust
v1:i32 = shl 3, 4     ; gives 48
v2:i32 = shl 1, 33    ; gives 2
```

## lshr and ashr

```text
RESULT = lshr A, COUNT
RESULT = ashr A, COUNT
```

Both shift right. `lshr` fills with zeros and is for unsigned numbers. `ashr` fills with copies of the sign bit and is for signed ones. The count works as for `shl`.

`exact` promises that no 1 bit is shifted out. For vectors, the count is a constant. `lshr` works on `i32x4`, `i64x2`, and `i16x8`, and `ashr` on `i32x4` and, except on x86-64, `i64x2`.

```rust
v1:i32 = lshr -8, 28    ; gives 15
v2:i32 = ashr -8, 1     ; gives -4
```

## rotl

```text
RESULT = rotl A, COUNT
```

Rotates left: the bits that leave at the top come back at the bottom. The [`rotate-form`](../../passes/rotate-form.md) pass makes it from two shifts and an `or`, on x86-64 and with a constant count.

```rust
v1:i32 = rotl 0x80000001, 1    ; gives 3
```

## clz and ctz

```text
RESULT = clz A
RESULT = ctz A
```

Count the zeros at the top (`clz`) or at the bottom (`ctz`). For 0, the result is the width: 32 or 64. `nz` promises that the operand isn't 0.

```rust
v1:i32 = clz 1    ; gives 31
v2:i32 = ctz 8    ; gives 3
v3:i32 = ctz 0    ; gives 32
```

## popcnt

```text
RESULT = popcnt A
```

Counts the bits that are 1.

```rust
v1:i32 = popcnt 255    ; gives 8
```

## bswap

```text
RESULT = bswap A
```

Reverses the order of the bytes, as you need when you read numbers from a network packet.

```rust
v1:i32 = bswap 0x01020304    ; gives 67305985
```

The result is `0x04030201`.
