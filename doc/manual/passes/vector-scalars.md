# `vector-scalars`

`vector-scalars` loads a number that's on its way into a vector straight into a vector register. It would otherwise pass through an integer register.

## Example

```cpp
#include <emmintrin.h>

__m128i both(const long *p) {
  return _mm_set1_epi64x(*p);
}
```

Compiled with `-O2`, the function looks like this in VIR before `vector-scalars` runs:

```rust hl_lines="4-5"
func @_Z4bothPKl %s0 {
b0:
  v0:ptr = param 0.0
  v1:i64 = load.8u v0 align 8
  v2:i64x2 = vsplat v1
  ret v2
}
```

And after:

```rust hl_lines="4-6"
func @_Z4bothPKl %s0 {
b0:
  v0:ptr = param 0.0
  v1:f64 = load.8 v0 align 8
  v2:f64x2 = vsplat v1
  v3:i64x2 = bitcast v2
  ret v3
}
```

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-vector-scalars`.

## Source

The pass is in [`src/vir/pass/vector-scalars.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/vector-scalars.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/vector-scalars`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/vector-scalars).
