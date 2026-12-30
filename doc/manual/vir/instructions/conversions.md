# Conversions

These instructions change the type or the width of a value.

In the examples, `va` is an `i32`, `vm` is an `i64`, `vp` is a pointer, and `vx` is an `f64`. Where a line has only constants, the comment is its result.

## ext

```text
RESULT = ext.WIDTHs A
RESULT = ext.WIDTHu A
```

Takes the lowest 1, 2, 4, or 8 bytes of `A` and extends them to the result's type. With `s`, the new bits are copies of the sign, and with `u` they're 0. The rest of `A` doesn't matter.

```rust
v1:i64 = ext.4s va
v2:i32 = ext.1s 255:i32    ; gives -1
v3:i32 = ext.1u 511:i32    ; gives 255
```

A cast to `short` is `ext.2s`, and a cast from `int` to `long` is `ext.4s`.

## trunc

```text
RESULT:i32 = trunc A
```

The low 32 bits of an `i64`.

```rust
v1:i32 = trunc 0x100000005    ; gives 5
```

## fext

```text
RESULT:f64 = fext A
```

An `f32` as an `f64`. The value stays exactly the same.

```rust
v1:f64 = fext 0x1.8p+0    ; gives 0x1.8p+0
```

## ftrunc

```text
RESULT:f32 = ftrunc A
```

An `f64` rounded to an `f32`.

```rust
v1:f32 = ftrunc vx
```

## hext

```text
RESULT = hext A
```

The value of a `_Float16`, whose bits are in the low half of an `i32`, as an `f32` or `f64`.

```rust
v1:f64 = hext 0x3c00    ; gives 0x1p+0
```

## htrunc

```text
RESULT:i32 = htrunc A
```

An `f32` or `f64` rounded to a `_Float16`. The result has its bits in the low half and zeros in the high one.

```rust
v1:i32 = htrunc vx
```

## s2f and u2f

```text
RESULT = s2f A
RESULT = u2f A
```

An integer as an `f32` or `f64`, rounded if it doesn't fit exactly. `s2f` takes a signed number, and `u2f` an unsigned one.

```rust
v1:f64 = s2f -3:i32    ; gives -0x1.8p+1
v2:f64 = u2f 3:i32     ; gives 0x1.8p+1
```

## f2s and f2u

```text
RESULT = f2s A
RESULT = f2u A
```

A floating-point number as a signed or unsigned integer, rounded toward 0. A NaN, or a number that the integer can't hold, is undefined.

```rust
v1:i32 = f2s -0x1.8p+1:f64    ; gives -3
```

## bitcast

```text
RESULT = bitcast A
```

The same bits as another type: between `i32` and `f32`, between `i64` and `f64`, or between two 128-bit vectors. This is `std::bit_cast`.

```rust
v1:i64 = bitcast vx
v2:i32 = bitcast 0x1p+0:f32    ; gives 1065353216
```

## p2i

```text
RESULT:i64 = p2i A
```

The address of a pointer as a number. If the pointer belongs to a slot, the slot is [exposed](../memory.md#exposed-slots) from then on. On `wasm32`, addresses have 32 bits, and the high half is 0.

```rust
v1:i64 = p2i vp
```

## i2p

```text
RESULT:ptr = i2p A
```

A number as a pointer. It may access any [exposed object](../memory.md#addresses-as-numbers). If the number is the unchanged result of a `p2i`, the pointer is the original one again.

`exposed` says that the second rule doesn't apply. The [`integer-addresses`](../../passes/integer-addresses.md) pass uses it.

```rust
v1:ptr = i2p vm
```
