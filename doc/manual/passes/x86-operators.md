# `x86-operators`

`x86-operators` simplifies x86-64's own vector instructions, the ones that intrinsics such as `_mm_min_ps` stand for.

## Example

```cpp
#include <smmintrin.h>

__m128 smaller(__m128 a, __m128 b) {
  return _mm_blendv_ps(b, a, _mm_cmplt_ps(a, b));
}

__m128i shifted(__m128i a) {
  return _mm_andnot_si128(_mm_cmpeq_epi32(a, a), a);
}

__m128 pick(__m128 a, __m128 b) {
  return a < b ? a : b;
}
```

Compiled with `-O2 -msse4.1`, the function looks like this in VIR before `x86-operators` runs:

```rust hl_lines="5-6"
func @_Z4pickDv4_fS_ %s0 {
b0:
  v0:i64x2 = param 0.0
  v1:i64x2 = param 1.0
  v2:i64x2 = x86 v0, v1, 73848
  v3:i64x2 = vbitsel v2, v0, v1
  ret v3
}
```

And after:

```rust hl_lines="5"
func @_Z4pickDv4_fS_ %s0 {
b0:
  v0:i64x2 = param 0.0
  v1:i64x2 = param 1.0
  v2:i64x2 = x86 v0, v1, 81
  ret v2
}
```

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for x86-64.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-x86-operators`.

## Source

The pass is in [`src/arch/x64/vir/operators.cpp`](https://github.com/jdahlin/vroom/blob/main/src/arch/x64/vir/operators.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp).
