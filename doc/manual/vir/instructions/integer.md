# Integer arithmetic

These instructions compute with `i32` and `i64`. A result that doesn't fit wraps around: only its low 32 or 64 bits are kept.

In the examples, `vm` and `vn` are `i64`. Where a line has only constants, the comment is its result.

Both operands have the type of the result. `add`, `sub`, `mul`, and `neg` can have `nsw` or `nuw`, which [promise](../semantics.md#flags-that-promise-something) that the signed or unsigned result doesn't overflow.

## add

```text
RESULT = add A, B
```

`A + B`. Also for vectors of integers, lane by lane.

```rust
v1:i64 = add vm, 1 nsw
v2:i32 = add 40, 2            ; gives 42
v3:i32 = add 0x7fffffff, 1    ; gives -2147483648
```

## sub

```text
RESULT = sub A, B
```

`A - B`. Also for vectors of integers.

```rust
v1:i32 = sub 5, 7    ; gives -2
```

## mul

```text
RESULT = mul A, B
```

`A * B`. Also for `i32x4` and `i16x8`.

```rust
v1:i64 = mul vm, 24 nsw
v2:i32 = mul 6, 7    ; gives 42
```

## sdiv

```text
RESULT = sdiv A, B
```

The signed quotient, rounded toward 0. To divide by 0 is undefined. The most negative number divided by -1 is itself.

`exact` promises that there's no remainder. A division by a constant then becomes a multiplication or a shift.

```rust
v1:i32 = sdiv -7, 2    ; gives -3
```

C++ leaves the most negative number divided by -1 undefined. VIR doesn't, because arm64 has a result for it.

## udiv

```text
RESULT = udiv A, B
```

The unsigned quotient. To divide by 0 is undefined. `exact` means the same as for `sdiv`.

```rust
v1:i32 = udiv 0xfffffffe, 2    ; gives 2147483647
```

## srem

```text
RESULT = srem A, B
```

The remainder of `sdiv`. It has the sign of `A`.

```rust
v1:i32 = srem -7, 2    ; gives -1
```

## urem

```text
RESULT = urem A, B
```

The remainder of `udiv`.

```rust
v1:i32 = urem 7, 4    ; gives 3
```

## neg

```text
RESULT = neg A
```

`0 - A`. Also for `i32x4` and `i64x2`.

```rust
v1:i32 = neg 5    ; gives -5
```

## umulhi and smulhi

```text
RESULT = umulhi A, B
RESULT = smulhi A, B
```

The high 64 bits of the 128-bit product, unsigned or signed. Together with `mul`, which gives the low 64 bits, you get the whole product. `umulhi` also works on `i16x8`, with the high 16 bits of each product.

```rust
v1:i64 = umulhi 0x100000000, 0x300000000    ; gives 3
v2:i64 = smulhi -1, 1                       ; gives -1
```

Division by a constant uses them: see [`constant-division`](../../passes/constant-division.md).

## umulwide

```text
RESULT:multi = umulwide A, B
```

Both halves of the unsigned product at once, on x86-64. `proj` 0 is the low half and `proj` 1 the high one, and both have to be right after it. The [`wide-products`](../../passes/wide-products.md) pass makes it from a `mul` and a `umulhi`.

```rust
v1:multi = umulwide vm, vn
v2:i64 = proj v1, 0
v3:i64 = proj v1, 1
```

## addc, subb, and carry

```text
RESULT = addc A, B, CARRY
RESULT = subb A, B, BORROW
RESULT:i32 = carry A
```

Arithmetic on numbers of several words, on x86-64. `addc` is `A + B + CARRY` and `subb` is `A - B - BORROW`, where the third operand is 0 or 1. `carry` is 1 if the instruction right before it overflowed as an unsigned number, and otherwise 0. The [`carry-chains`](../../passes/carry-chains.md) pass makes them.

```rust
v1:i64 = add vm, vn
v2:i32 = carry v1
v3:i64 = addc vm, vn, v2
```

## crc32c64

```text
RESULT:i64 = crc32c64 A, B
```

Updates the CRC-32C checksum in the low 32 bits of `A` with the bytes of `B`. The instruction uses 1, 2, 4, or 8 bytes. The text form doesn't show how many, so a printed function that uses fewer bytes than were meant reads the same.

```rust
v1:i64 = crc32c64 vm, vn
```
