# `x86-vector-elements`

`x86-vector-elements` does what [`vector-elements`](vector-elements.md) does, for the 256-bit and 512-bit vectors of AVX2 and AVX-512.

## Example

```cpp
typedef long long Longs __attribute__((vector_size(32)));

Longs same(long long x) {
  return Longs{x, x, x, x};
}
```

Compiled with `-O2 -mavx2`, the function looks like this in VIR before `x86-vector-elements` runs:

```rust hl_lines="9"
func @_Z4samex %s0 {
  slot $0 size 32 align 32 hint 0
b0:
  v0:i64 = param 0.0
  store.8 $0, v0 align 32
  store.8 $0+8, v0 align 8
  store.8 $0+16, v0 align 16
  store.8 $0+24, v0 align 8
  v1:i64x4 = load.8 $0 align 32
  ret v1
}
```

And after:

```rust hl_lines="9"
func @_Z4samex %s0 {
  slot $0 size 32 align 32 hint 0
b0:
  v0:i64 = param 0.0
  store.8 $0, v0 align 32
  store.8 $0+8, v0 align 8
  store.8 $0+16, v0 align 16
  store.8 $0+24, v0 align 8
  v1:i64x4 = vsplat v0
  ret v1
}
```

## When it runs

It runs at every level. It works for x86-64.

It runs more than once, and each place in the pipeline has a name of its own: `x86-vector-elements-below-o2` and `x86-vector-elements`. [The order of the passes](../passes.md#order) shows each of them in its place.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-x86-vector-elements-below-o2,-x86-vector-elements`.

## Source

The pass is in [`src/arch/x64/vir/vector-elements.cpp`](https://github.com/jdahlin/vroom/blob/main/src/arch/x64/vir/vector-elements.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp).
