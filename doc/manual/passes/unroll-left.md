# `unroll-left`

`unroll-left` writes out every round of a loop of 9 to 16 rounds that [`vectorize`](vectorize.md) had the chance to take and didn't.

## Example

```cpp
int product(int *const *row, int *const *column, int j) {
  int sum = 0;
  for (int k = 0; k < 10; k++)
    sum += row[k][k] * column[k][j];
  return sum;
}
```

Compiled with `-O2`, the function looks like this in VIR before `unroll-left` runs:

```rust hl_lines="7-8 10-12 27-28"
func @_Z7productPKPiS1_i %s0 {
b0:
  v0:ptr = param 0.0
  v1:ptr = param 1.0
  v2:i64 = param 2.0
  v3:i32 = trunc v2
  br b1(0, 0)
b1(v4:i32, v5:i32):
  v6:i64 = ext.4s v5
  v7:i32 = icmp.slt v5, 10
  brif v7, b2, b3
b2:
  v8:i64 = mul v6, 8 nsw
  v9:ptr = ptradd v0, v8
  v10:ptr = load.8 v9 align 8 tag 9
  v11:i64 = mul v6, 4 nsw
  v12:ptr = ptradd v10, v11
  v13:i32 = load.4u v12 align 4 tag 3
  v14:ptr = ptradd v1, v8
  v15:ptr = load.8 v14 align 8 tag 9
  v16:i64 = ext.4s v3
  v17:i64 = mul v16, 4 nsw
  v18:ptr = ptradd v15, v17
  v19:i32 = load.4u v18 align 4 tag 3
  v20:i32 = mul v13, v19 nsw
  v21:i32 = add v4, v20 nsw
  v22:i32 = add v5, 1 nsw
  br b1(v21, v22) finite
b3:
  v23:i64 = ext.4u v4
  ret v23
}
```

And after:

```rust hl_lines="7-16 18-25 40-50"
func @_Z7productPKPiS1_i %s0 {
b0:
  v0:ptr = param 0.0
  v1:ptr = param 1.0
  v2:i64 = param 2.0
  v3:i32 = trunc v2
  v4:i64 = ext.4s 0:i32
  v5:i32 = icmp.slt 0:i32, 10:i32
  v6:i64 = mul v4, 8 nsw
  v7:ptr = ptradd v0, v6
  v8:ptr = load.8 v7 align 8 tag 9
  v9:i64 = mul v4, 4 nsw
  v10:ptr = ptradd v8, v9
  v11:i32 = load.4u v10 align 4 tag 3
  v12:ptr = ptradd v1, v6
  v13:ptr = load.8 v12 align 8 tag 9
  v14:i64 = ext.4s v3
  v15:i64 = mul v14, 4 nsw
  v16:ptr = ptradd v13, v15
  v17:i32 = load.4u v16 align 4 tag 3
  v18:i32 = mul v11, v17 nsw
  v19:i32 = add 0, v18 nsw
  v20:i32 = add 0, 1 nsw
  v21:i64 = ext.4s 1:i32
  v22:i32 = icmp.slt 1:i32, 10:i32
  v23:i64 = mul v21, 8 nsw
  v24:ptr = ptradd v0, v23
  v25:ptr = load.8 v24 align 8 tag 9
  v26:i64 = mul v21, 4 nsw
  v27:ptr = ptradd v25, v26
  v28:i32 = load.4u v27 align 4 tag 3
  v29:ptr = ptradd v1, v23
  v30:ptr = load.8 v29 align 8 tag 9
  v31:i64 = ext.4s v3
  v32:i64 = mul v31, 4 nsw
  v33:ptr = ptradd v30, v32
  v34:i32 = load.4u v33 align 4 tag 3
  v35:i32 = mul v28, v34 nsw
  v36:i32 = add v19, v35 nsw
  v37:i32 = add 1, 1 nsw
  v38:i64 = ext.4s 2:i32
  v39:i32 = icmp.slt 2:i32, 10:i32
  v40:i64 = mul v38, 8 nsw
  v41:ptr = ptradd v0, v40
  v42:ptr = load.8 v41 align 8 tag 9
  v43:i64 = mul v38, 4 nsw
  v44:ptr = ptradd v42, v43
  v45:i32 = load.4u v44 align 4 tag 3
  v46:ptr = ptradd v1, v40
  v47:ptr = load.8 v46 align 8 tag 9
  ; ... 133 more lines
```

## Notes

The limit is 256 instructions in all.

## When it runs

It runs at `-O2`, `-O3` and `-Ofast`, but not at `-Os` and `-Oz`. It works for every architecture.

To turn it off, use [`-fno-unroll-loops`](../options/unroll-loops.md).

## Source

The pass is in [`src/vir/pass/unroll.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/unroll.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/unroll-left`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/unroll-left).
