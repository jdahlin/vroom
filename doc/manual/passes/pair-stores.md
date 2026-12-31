# `pair-stores`

`pair-stores` stores a vector once instead of storing its two halves side by side.

## Example

```cpp
typedef double Pair __attribute__((vector_size(16)));

void put(double *p, Pair v) {
  p[0] = v[0];
  p[1] = v[1];
}
```

Compiled with `-O1`, the function looks like this in VIR before `pair-stores` runs:

```rust hl_lines="7 10"
func @_Z3putPdDv2_d %s0 {
b0:
  v0:ptr = param 0.0
  v1:i64x2 = param 1.0
  v2:f64x2 = bitcast v1
  v3:f64 = vextract v2, 0
  store.8 v0, v3 align 8 tag 7
  v4:f64 = vextract v2, 1
  v5:ptr = ptradd v0, 8
  store.8 v5, v4 align 8 tag 7
  ret
}
```

And after:

```rust hl_lines="9"
func @_Z3putPdDv2_d %s0 {
b0:
  v0:ptr = param 0.0
  v1:i64x2 = param 1.0
  v2:f64x2 = bitcast v1
  v3:f64 = vextract v2, 0
  v4:f64 = vextract v2, 1
  v5:ptr = ptradd v0, 8
  store.8 v0, v1 align 8
  ret
}
```

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-pair-stores`.

## Source

The pass is in [`src/vir/pass/pair-stores.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/pair-stores.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/pair-stores`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/pair-stores).
