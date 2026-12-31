# `hoist-loop-addresses`

`hoist-loop-addresses` adds a pointer and an index once in front of a loop when the loop changes neither.

## Example

```cpp
double column(int n, const double (*a)[2000], const double *y) {
  double s = 0;
  for (int i = 0; i < n; i++)
    for (int j = 0; j < 2000; j++)
      s += a[j][i] * y[j];
  return s;
}
```

Compiled with `-O1`, the function looks like this in VIR before `hoist-loop-addresses` runs:

```rust hl_lines="19"
func @_Z6columniPA2000_KdPS_ %s0 {
b0:
  v0:i64 = param 0.0
  v1:ptr = param 1.0
  v2:ptr = param 2.0
  v3:i32 = trunc v0
  v4:i64 = ext.4s v3
  v5:i64 = mul v4, 8
  br b1(0x0p+0, 0)
b1(v6:f64, v7:i64):
  v8:i32 = icmp.slt v7, v5
  brif v8, b2, b6
b2:
  br b3(v6, 0, 0)
b3(v9:f64, v10:i64, v11:i64):
  v12:i32 = icmp.slt v10, 32000000
  brif v12, b4, b5
b4:
  v13:ptr = ptradd v1, v10
  v14:ptr = ptradd v13, v7
  v15:f64 = load.8 v14 align 8 tag 7
  v16:ptr = ptradd v2, v11
  v17:f64 = load.8 v16 align 8 tag 7
  v18:f64 = fmul v15, v17
  v19:f64 = fadd v9, v18
  v20:i64 = add v10, 16000
  v21:i64 = add v11, 8
  br b3(v19, v20, v21) finite
b5:
  v22:i64 = add v7, 8
  br b1(v9, v22) finite
b6:
  ret v6
}
```

And after:

```rust hl_lines="14"
func @_Z6columniPA2000_KdPS_ %s0 {
b0:
  v0:i64 = param 0.0
  v1:ptr = param 1.0
  v2:ptr = param 2.0
  v3:i32 = trunc v0
  v4:i64 = ext.4s v3
  v5:i64 = mul v4, 8
  br b1(0x0p+0, 0)
b1(v6:f64, v7:i64):
  v8:i32 = icmp.slt v7, v5
  brif v8, b2, b6
b2:
  v9:ptr = ptradd v1, v7
  br b3(v6, 0, 0)
b3(v10:f64, v11:i64, v12:i64):
  v13:i32 = icmp.slt v11, 32000000
  brif v13, b4, b5
b4:
  v14:ptr = ptradd v9, v11
  v15:f64 = load.8 v14 align 8 tag 7
  v16:ptr = ptradd v2, v12
  v17:f64 = load.8 v16 align 8 tag 7
  v18:f64 = fmul v15, v17
  v19:f64 = fadd v10, v18
  v20:i64 = add v11, 16000
  v21:i64 = add v12, 8
  br b3(v19, v20, v21) finite
b5:
  v22:i64 = add v7, 8
  br b1(v10, v22) finite
b6:
  ret v6
}
```

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

To turn it off, use [`-fno-hoist-loop-addresses`](../options/hoist-loop-addresses.md).

## Source

The pass is in [`src/vir/pass/hoist-loop-addresses.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/hoist-loop-addresses.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp).
