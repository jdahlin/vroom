# Vector types

A vector type holds several numbers, and an operator works on all of them at once. This page shows how to use them without the functions of a particular processor.

```c
typedef float float4 __attribute__((vector_size(16)));

float4 scale(float4 a, float4 b, float4 c) { return a * b + c; }
```

The 16 is a size in bytes, so this type holds four `float`. In [VIR](../vir/index.md), the form in which `v++` optimizes, the function has one multiplication and one addition, each for all four numbers:

```rust
func @scale %s0 {
b0:
  v0:i64x2 = param 0.0
  v1:i64x2 = param 1.0
  v2:i64x2 = param 2.0
  v3:f32x4 = bitcast v0
  v4:f32x4 = bitcast v1
  v5:f32x4 = fmul v3, v4
  v6:f32x4 = bitcast v2
  v7:f32x4 = fadd v5, v6
  v8:i64x2 = bitcast v7
  ret v8
}
```

## What you can do

| Operation | Example | C | C++ |
| --- | --- | --- | --- |
| Arithmetic and bits | `a + b`, `a * 2`, `a << 1` | yes | yes |
| Compare, giving 0 or -1 in each place | `a < b` | yes | yes |
| Choose | `a > 2 ? a : -a` | no | yes |
| Read or write one number | `a[2] = 9` | yes | yes |
| Names of places, with `ext_vector_type` | `a.y`, `a.wzyx` | yes | yes |
| Vectors of `bool`, with `ext_vector_type` | `b[2]` | yes | yes |
| Rearrange | `__builtin_shufflevector(a, a, 3, 2, 1, 0)` | yes | yes |
| Rearrange, GCC's way | `__builtin_shuffle(a, order)` | no | no |
| Change the type of each number | `__builtin_convertvector(a, int4)` | yes | yes |
| Add all, or find the largest | `__builtin_reduce_add(a)`, `__builtin_reduce_max(a)` | yes | yes |
| Largest, or absolute value, in each place | `__builtin_elementwise_max(a, b)`, `__builtin_elementwise_abs(a)` | yes | yes |
| Mathematics in each place | `__builtin_elementwise_sqrt(a)`, `__builtin_elementwise_sin(a)` | no | yes |

A vector can be larger than the processor's registers. `v++` then uses several registers.

## Vectors as arguments

A function that takes or returns a vector of 32 bytes passes it in one register with AVX, and in memory without. Compile the caller and the function with the same options, or the program reads the wrong place. `v++` warns with `-Wpsabi` when AVX is off.

## Code for arm64

In C, most of these operators work on one number at a time on arm64, which is much slower. [Code for arm64](../processors/arm64.md) has the details.

## Functions for one processor

`<immintrin.h>`, `<arm_neon.h>`, and `<wasm_simd128.h>` have functions for single instructions. The pages for [x86-64](../processors/x86-64.md), [arm64](../processors/arm64.md), and [WebAssembly](../processors/webassembly.md) say what's in them.
