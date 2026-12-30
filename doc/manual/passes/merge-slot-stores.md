# `merge-slot-stores`

`merge-slot-stores` fills a frame slot with one store when it's filled in pieces and then read whole. It's [`merge-stores`](merge-stores.md) for local memory.

## Example

```cpp
typedef int Ints __attribute__((vector_size(32)));

Ints same(int x) {
  return Ints{x, x, x, x, x, x, x, x};
}
```

Compiled with `-O1 -mavx2`, the function looks like this in VIR before `merge-slot-stores` runs:

```rust hl_lines="6-8 10-12"
func @_Z4samei %s0 {
  slot $0 size 32 align 32 hint 0
b0:
  v0:i64 = param 0.0
  store.4 $0, v0 align 32
  store.4 $0+4, v0 align 4
  store.4 $0+8, v0 align 8
  store.4 $0+12, v0 align 4
  store.4 $0+16, v0 align 16
  store.4 $0+20, v0 align 4
  store.4 $0+24, v0 align 8
  store.4 $0+28, v0 align 4
  v1:i32 = trunc v0
  v2:i64x4 = x86 v1, v1, 76
  ret v2
}
```

And after:

```rust hl_lines="5-6"
func @_Z4samei %s0 {
  slot $0 size 32 align 32 hint 0
b0:
  v0:i64 = param 0.0
  v1:i32 = trunc v0
  v2:i32x4 = vsplat v1
  store.4 $0, v2 align 32
  store.4 $0+16, v2 align 16
  v3:i32 = trunc v0
  v4:i64x4 = x86 v3, v3, 76
  ret v4
}
```

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-merge-slot-stores`.

## Source

The pass is in [`src/vir/pass/merge-stores.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/merge-stores.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/merge-slot-stores`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/merge-slot-stores).
