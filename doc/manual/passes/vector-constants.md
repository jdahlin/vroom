# `vector-constants`

`vector-constants` makes one constant of a vector that's filled in from constants piece by piece. The code then loads the whole vector from read-only data.

## Example

```cpp
#include <immintrin.h>

__m256i numbers() {
  return _mm256_setr_epi64x(1, 2, 3, 4);
}
```

Compiled with `-O2 -mavx2`, the function looks like this in VIR before `vector-constants` runs:

```rust hl_lines="8"
func @_Z7numbersv %s0 {
  slot $0 size 32 align 32 hint 0
b0:
  store.8 $0, 1:i64 align 32
  store.8 $0+8, 2:i64 align 8
  store.8 $0+16, 3:i64 align 16
  store.8 $0+24, 4:i64 align 8
  v0:i64x4 = load.8 $0 align 32
  ret v0
}
```

And after:

```rust hl_lines="8"
func @_Z7numbersv %s0 {
  slot $0 size 32 align 32 hint 0
b0:
  store.8 $0, 1:i64 align 32
  store.8 $0+8, 2:i64 align 8
  store.8 $0+16, 3:i64 align 16
  store.8 $0+24, 4:i64 align 8
  v0:i64x4 = vconst 0x1, 0x0, 0x2, 0x0, 0x3, 0x0, 0x4, 0x0
  ret v0
}
```

## Notes

It runs for x86-64 and arm64, and for WebAssembly with `-msimd128`.

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for x86-64, arm64, and WebAssembly with `-msimd128`.

It runs more than once, and each place in the pipeline has a name of its own: `vector-constants` and `vector-constants-again`. [The order of the passes](../passes.md#order) shows each of them in its place.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-vector-constants,-vector-constants-again`.

## Source

The pass is in [`src/vir/pass/vector-constants.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/vector-constants.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/vector-constants`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/vector-constants).
