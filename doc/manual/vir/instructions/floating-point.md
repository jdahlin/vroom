# Floating-point arithmetic

These instructions compute with `f32` and `f64`, and lane by lane with `f32x4` and `f64x2`. Results are rounded to the nearest number. [Floating point](../floating-point.md) has the rules that apply to all of them.

In the examples, `vx` and `vy` are `f64`. Where a line has only constants, the comment is its result.

## fadd, fsub, fmul, and fdiv

```text
RESULT = fadd A, B
RESULT = fsub A, B
RESULT = fmul A, B
RESULT = fdiv A, B
```

Add, subtract, multiply, and divide. To divide by 0 isn't undefined here: it gives an infinity or a NaN.

```rust
v1:f64 = fmul vx, vy
v2:f64 = fadd v1, 0x1p+0
v3:f64 = fadd 0x1.8p+1, 0x1p+0    ; gives 0x1p+2
v4:f64 = fdiv 0x1p+0, 0x1p+1      ; gives 0x1p-1
```

## fma

```text
RESULT = fma A, B, C
```

`A * B + C`, rounded only once. `negp` negates the product, and `negc` negates `C`. `contracted` says that the source had two operations that the compiler [put together](../floating-point.md#multiply-and-add-in-one-step).

```rust
v1:f64 = fma vx, vy, vx negc
v2:f64 = fma 0x1p+1, 0x1.8p+1, 0x1p+0    ; gives 0x1.cp+2
```

## fneg

```text
RESULT = fneg A
```

Flips the sign bit, also of a NaN or a zero.

```rust
v1:f64 = fneg 0x1p+0    ; gives -0x1p+0
```

## fabs

```text
RESULT = fabs A
```

Clears the sign bit.

```rust
v1:f64 = fabs -0x1p+0    ; gives 0x1p+0
```

## fsqrt

```text
RESULT = fsqrt A
```

The square root, rounded. A negative number gives a NaN.

```rust
v1:f64 = fsqrt 0x1.2p+3    ; gives 0x1.8p+1
```

## fround

```text
RESULT = fround A MODE
```

Rounds to an integral number, which stays a floating-point number. The mode is one of these:

| Mode | Rounds | Library function |
| --- | --- | --- |
| `even` | To the nearest, and to the even one of two that are equally near | `roundeven` |
| `up` | Toward positive infinity | `ceil` |
| `down` | Toward negative infinity | `floor` |
| `zero` | Toward zero | `trunc` |
| `away` | To the nearest, and away from zero when two are equally near | `round` |
| `current` | As the processor's rounding mode says | `rint` |
| `quiet` | The same, without raising the inexact flag | `nearbyint` |

```rust
v1:f64 = fround 0x1.4p+1 away    ; gives 0x1.8p+1
```

Only arm64 has it.

## fmin and fmax

```text
RESULT = fmin A, B [number]
RESULT = fmax A, B [number]
```

`fmin` is `A < B ? A : B`, and `fmax` is `A > B ? A : B`. If one is a NaN, or if they're 0.0 and -0.0, you get `B`. That's what the x86-64 instructions do, and it isn't the same as `std::fmin`. The [`float-extremes`](../../passes/float-extremes.md) pass makes them, on x86-64 and on WebAssembly with SIMD.

With `number`, they're the C library's `fmin` and `fmax`: if one is a NaN, you get the other, and -0.0 is less than 0.0. That's what arm64's `fminnm` and `fmaxnm` do, and [`math-calls`](../../passes/math-calls.md) makes them there.

```rust
v1:f64 = fmin 0x1p+0, 0x1p+1    ; gives 0x1p+0
v2:f64 = fmax 0x1p+0, 0x1p+1    ; gives 0x1p+1
```
