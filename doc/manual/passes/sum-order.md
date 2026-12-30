# `sum-order`

`sum-order` adds the terms of a sum in the order in which they're ready. A term that takes long to compute comes last.

## Example

```cpp
unsigned round(unsigned a, unsigned x, unsigned y) {
  unsigned f = (x * y) ^ (x >> 3);
  return f + a + x + 77;
}
```

Compiled with `-O2`, the function looks like this in VIR before `sum-order` runs:

```rust hl_lines="14"
func @_Z5roundjjj %s0 {
b0:
  v0:i64 = param 0.0
  v1:i64 = param 1.0
  v2:i64 = param 2.0
  v3:i32 = trunc v0
  v4:i32 = trunc v1
  v5:i32 = trunc v2
  v6:i32 = mul v4, v5
  v7:i32 = lshr v4, 3
  v8:i32 = xor v6, v7
  v9:i32 = add v8, v3
  v10:i32 = add v9, v4
  v11:i32 = add v10, 77
  v12:i64 = ext.4u v11
  ret v12
}
```

And after:

```rust hl_lines="13"
func @_Z5roundjjj %s0 {
b0:
  v0:i64 = param 0.0
  v1:i64 = param 1.0
  v2:i64 = param 2.0
  v3:i32 = trunc v0
  v4:i32 = trunc v1
  v5:i32 = trunc v2
  v6:i32 = mul v4, v5
  v7:i32 = lshr v4, 3
  v8:i32 = xor v6, v7
  v9:i32 = add v3, v4
  v10:i32 = add v9, 77
  v11:i32 = add v10, v8
  v12:i64 = ext.4u v11
  ret v12
}
```

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-sum-order`.

## Source

The pass is in [`src/vir/pass/sum-order.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/sum-order.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/sum-order`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/sum-order).
