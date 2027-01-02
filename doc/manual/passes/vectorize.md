# `vectorize`

`vectorize` makes a loop work on several elements at a time. The vector loop comes first, and the original loop runs the rounds that are left.

## Example

```cpp
void add(int *__restrict a, const int *__restrict b, int n) {
  for (int i = 0; i < n; i++)
    a[i] += b[i];
}
```

Compiled with `-O2`, the function looks like this in VIR before `vectorize` runs:

```rust
func @_Z3addPiPKii %s0 {
b0:
  v0:ptr = param 0.0
  v1:ptr = param 1.0
  v2:i64 = param 2.0
  v3:i32 = trunc v2
  br b1(0)
b1(v4:i32):
  v5:i64 = ext.4s v4
  v6:i32 = icmp.slt v4, v3
  brif v6, b2, b3
b2:
  v7:i64 = mul v5, 4 nsw
  v8:ptr = ptradd v1, v7
  v9:i32 = load.4u v8 align 4 tag 3
  v10:ptr = ptradd v0, v7
  v11:i32 = load.4u v10 align 4 tag 3
  v12:i32 = add v11, v9 nsw
  store.4 v10, v12 align 4 tag 3
  v13:i32 = add v4, 1 nsw
  br b1(v13) finite
b3:
  ret
}
```

And after:

```rust hl_lines="7-12 14-49"
func @_Z3addPiPKii %s0 {
b0:
  v0:ptr = param 0.0
  v1:ptr = param 1.0
  v2:i64 = param 2.0
  v3:i32 = trunc v2
  br b1
b1:
  v4:i64 = ext.4s v3
  v5:i32 = icmp.sge v4, 8
  brif v5, b3, b2
b2:
  br b9(0)
b3:
  v6:i64 = and v4, -8
  v7:i64 = shl v6, 2
  v8:i64 = shl v6, 2
  v9:i64 = psub v0, v1
  v10:i64 = add v9, 15
  v11:i32 = icmp.ult v10, 31
  v12:i32 = icmp.ne v9, 0
  v13:i32 = and v11, v12
  brif v13, b4, b5
b4:
  br b9(0)
b5:
  br b6(v6, 0, 0)
b6(v14:i64, v15:i32, v16:i64):
  v17:ptr = ptradd v1, v16
  v18:i32x4 = load.4 v17 align 4 tag 3
  v19:ptr = ptradd v0, v16
  v20:i32x4 = load.4 v19 align 4 tag 3
  v21:i32x4 = add v20, v18
  store.4 v19, v21 align 4 tag 3
  v22:i64 = add v16, 16
  v23:ptr = ptradd v1, v22
  v24:i32x4 = load.4 v23 align 4 tag 3
  v25:ptr = ptradd v0, v22
  v26:i32x4 = load.4 v25 align 4 tag 3
  v27:i32x4 = add v26, v24
  store.4 v25, v27 align 4 tag 3
  v28:i64 = add v16, 32
  v29:i32 = icmp.ne v28, v7
  brif v29, b7, b8
b7:
  br b6(v14, v15, v28)
b8:
  v30:i32 = trunc v6
  br b9(v30)
b9(v31:i32):
  ; ... 18 more lines
```

## Notes

See [`-fvectorize`](../options/vectorize.md) for which loops it takes and how to find out why a loop wasn't.

## When it runs

It runs at `-O2`, `-O3`, `-Ofast` and `-Os`, but not at `-Oz`. It works for every architecture.

To turn it off, use [`-fno-vectorize`](../options/vectorize.md).

## Source

The pass is in [`src/vir/pass/vectorize.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/vectorize.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/vectorize`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/vectorize).
