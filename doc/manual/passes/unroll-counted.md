# `unroll-counted`

`unroll-counted` runs 2, 4 or 8 rounds of a small loop at a time. The number of rounds has to be known when the loop starts, not when you compile. A second loop runs the rounds that are left.

## Example

```cpp
long sum(const long *p, const long *q, long n) {
  long s = 0;
  for (long i = 0; i < n; i++)
    s = s * 3 + p[i];
  return s;
}
```

Compiled with `-O2`, the function looks like this in VIR before `unroll-counted` runs:

```rust hl_lines="6"
func @_Z3sumPKlS0_l %s0 {
b0:
  v0:ptr = param 0.0
  v1:ptr = param 1.0
  v2:i64 = param 2.0
  br b1(0, 0)
b1(v3:i64, v4:i64):
  v5:i32 = icmp.slt v4, v2
  brif v5, b2, b3
b2:
  v6:i64 = mul v3, 3 nsw
  v7:i64 = mul v4, 8 nsw
  v8:ptr = ptradd v0, v7
  v9:i64 = load.8u v8 align 8 tag 4
  v10:i64 = add v6, v9 nsw
  v11:i64 = add v4, 1 nsw
  br b1(v10, v11) finite
b3:
  ret v3
}
```

And after:

```rust hl_lines="6-12 14-44"
func @_Z3sumPKlS0_l %s0 {
b0:
  v0:ptr = param 0.0
  v1:ptr = param 1.0
  v2:i64 = param 2.0
  v3:i64 = add v2, -3
  v4:i32 = icmp.slt v3, v2
  brif v4, b2, b1
b1:
  br b6(0, 0) finite
b2:
  br b3(0, 0) finite
b3(v5:i64, v6:i64):
  v7:i32 = icmp.slt v6, v3
  brif v7, b4, b5
b4:
  v8:i64 = mul v5, 3 nsw
  v9:i64 = mul v6, 8 nsw
  v10:ptr = ptradd v0, v9
  v11:i64 = load.8u v10 align 8 tag 4
  v12:i64 = add v8, v11 nsw
  v13:i64 = add v6, 1 nsw
  v14:i64 = mul v12, 3 nsw
  v15:i64 = mul v13, 8 nsw
  v16:ptr = ptradd v0, v15
  v17:i64 = load.8u v16 align 8 tag 4
  v18:i64 = add v14, v17 nsw
  v19:i64 = add v6, 2 nsw
  v20:i64 = mul v18, 3 nsw
  v21:i64 = mul v19, 8 nsw
  v22:ptr = ptradd v0, v21
  v23:i64 = load.8u v22 align 8 tag 4
  v24:i64 = add v20, v23 nsw
  v25:i64 = add v6, 3 nsw
  v26:i64 = mul v24, 3 nsw
  v27:i64 = mul v25, 8 nsw
  v28:ptr = ptradd v0, v27
  v29:i64 = load.8u v28 align 8 tag 4
  v30:i64 = add v26, v29 nsw
  v31:i64 = add v6, 4 nsw
  br b3(v30, v31) finite
b5:
  br b6(v5, v6) finite
b6(v32:i64, v33:i64) short:
  v34:i32 = icmp.slt v33, v2
  brif v34, b7, b8
b7:
  v35:i64 = mul v32, 3 nsw
  v36:i64 = mul v33, 8 nsw
  v37:ptr = ptradd v0, v36
  v38:i64 = load.8u v37 align 8 tag 4
  v39:i64 = add v35, v38 nsw
  v40:i64 = add v33, 1 nsw
  br b6(v39, v40) finite
b8:
  ret v32
}
```

## When it runs

It runs at `-O2`, `-O3` and `-Ofast`, but not at `-Os` and `-Oz`. It works for every architecture.

To turn it off, use [`-fno-unroll-loops`](../options/unroll-loops.md).

## Source

The pass is in [`src/vir/pass/unroll-counted.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/unroll-counted.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/unroll-counted`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/unroll-counted).
