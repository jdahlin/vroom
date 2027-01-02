# `slp`

`slp` computes things that straight code does several times over in the lanes of one vector. The name stands for superword-level parallelism.

## Example

```cpp
struct Point { float x, y; };

Point scale(const Point &p, float by) {
  return {p.x * by, p.y * by};
}
```

Compiled with `-O2`, the function looks like this in VIR before `slp` runs:

```rust hl_lines="5-9 11"
func @_Z5scaleRK5Pointf %s0 {
b0:
  v0:ptr = param 0.0 nonnull align 4
  v1:f32 = param 1.0
  v2:f32 = load.4 v0 align 4 tag 6
  v3:f32 = fmul v2, v1
  v4:ptr = ptradd v0, 4
  v5:f32 = load.4 v4 align 4 tag 6
  v6:f32 = fmul v5, v1
  v7:f32x4 = vsplat v3
  v8:f32x4 = vinsert v7, v6, 1
  v9:f64x2 = bitcast v8
  v10:f64 = vextract v9, 0
  ret v10
}
```

And after:

```rust hl_lines="5-8 10-14"
func @_Z5scaleRK5Pointf %s0 {
b0:
  v0:ptr = param 0.0 nonnull align 4
  v1:f32 = param 1.0
  v2:f64 = load.8 v0 align 4
  v3:f64x2 = vsplat v2
  v4:f64x2 = vinsert v3, 0x0p+0, 1
  v5:f32x4 = bitcast v4
  v6:f32x4 = vsplat v1
  v7:f64x2 = bitcast v6
  v8:f64 = vextract v7, 0
  v9:f64x2 = vsplat v8
  v10:f32x4 = bitcast v9
  v11:f32x4 = fmul v5, v10
  v12:f64x2 = bitcast v11
  v13:f64 = vextract v12, 0
  ret v13
}
```

## Notes

It handles two doubles or longs, four floats or ints, or two floats.

## When it runs

It runs from `-O2`: at `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for x86-64 and arm64.

To turn it off, use [`-fno-slp-vectorize`](../options/vectorize.md).

## Source

The pass is in [`src/vir/pass/slp.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/slp.cpp) and [`src/vir/pass/slp/`](https://github.com/jdahlin/vroom/tree/main/src/vir/pass/slp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/slp`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/slp).
