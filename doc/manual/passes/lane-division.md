# `lane-division`

`lane-division` divides the eight 16-bit elements of a vector by a constant with a multiplication. x86-64 has no instruction that divides a vector of integers.

## Example

```cpp
typedef unsigned short Words __attribute__((vector_size(16)));

Words shade(Words x) {
  const Words by = Words{} + (unsigned short)255;
  return x / by;
}
```

Compiled with `-O2`, the function looks like this in VIR before `lane-division` runs:

```rust hl_lines="4 6-7"
func @_Z5shadeDv8_t %s0 {
b0:
  v0:i64x2 = param 0.0
  v1:i64x2 = vsplat 71777214294589695
  v2:i16x8 = bitcast v0
  v3:i16x8 = bitcast v1
  v4:i16x8 = udiv v2, v3
  v5:i64x2 = bitcast v4
  ret v5
}
```

And after:

```rust hl_lines="5-7"
func @_Z5shadeDv8_t %s0 {
b0:
  v0:i64x2 = param 0.0
  v1:i16x8 = bitcast v0
  v2:i16x8 = vsplat 32897
  v3:i16x8 = umulhi v1, v2
  v4:i16x8 = lshr v3, 7:i32
  v5:i64x2 = bitcast v4
  ret v5
}
```

## Notes

Other divisors are done one element at a time.

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for x86-64.

You can't turn it off, because the code generator relies on it.

## Source

The pass is in [`src/vir/pass/lane-division.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/lane-division.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/lane-division`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/lane-division).
