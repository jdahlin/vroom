# `wide-stores`

`wide-stores` makes one 32-byte store of two 16-byte stores of the same vector in a loop.

## Example

```cpp
typedef unsigned Pattern __attribute__((vector_size(32)));

void fill(unsigned *p, unsigned x, int count) {
  const Pattern w = {x, x, x, x, x, x, x, x};
  while (count >= 8) {
    __builtin_memcpy(p, &w, sizeof w);
    p += 8;
    count -= 8;
  }
}
```

Compiled with `-O1 -mavx`, the function looks like this in VIR before `wide-stores` runs:

```rust hl_lines="14-16"
func @_Z4fillPjji %s0 {
b0:
  v0:ptr = param 0.0
  v1:i64 = param 1.0
  v2:i64 = param 2.0
  v3:i32 = trunc v2
  v4:i32 = trunc v1
  v5:i32x4 = vsplat v4
  br b1(v0, v3)
b1(v6:ptr, v7:i32):
  v8:i32 = icmp.sge v7, 8
  brif v8, b2, b3
b2:
  store.4 v6, v5
  v9:ptr = ptradd v6, 16
  store.4 v9, v5
  v10:ptr = ptradd v6, 32
  v11:i32 = sub v7, 8 nsw
  br b1(v10, v11) finite
b3:
  ret
}
```

And after:

```rust hl_lines="9 15"
func @_Z4fillPjji %s0 {
b0:
  v0:ptr = param 0.0
  v1:i64 = param 1.0
  v2:i64 = param 2.0
  v3:i32 = trunc v2
  v4:i32 = trunc v1
  v5:i32x4 = vsplat v4
  v6:i64x4 = vjoin v5, v5
  br b1(v0, v3)
b1(v7:ptr, v8:i32):
  v9:i32 = icmp.sge v8, 8
  brif v9, b2, b3
b2:
  store.8 v7, v6
  v10:ptr = ptradd v7, 32
  v11:i32 = sub v8, 8 nsw
  br b1(v10, v11) finite
b3:
  ret
}
```

## Notes

It runs for x86-64 with AVX.

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for x86-64.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-wide-stores`.

## Source

The pass is in [`src/vir/pass/wide-stores.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/wide-stores.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/wide-stores`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/wide-stores).
