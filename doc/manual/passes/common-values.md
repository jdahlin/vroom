# `common-values`

`common-values` reuses an integer that the function has already computed. The passes that rewrite addresses leave some parts computed twice.

## Example

```cpp
void sum(int *r, const int *a, int n) {
  *r += a[n];
  *r += a[n + 1];
  *r += a[n + 2];
}
```

Compiled with `-O2`, the function looks like this in VIR before `common-values` runs:

```rust hl_lines="14"
func @_Z3sumPiPKii %s0 {
b0:
  v0:ptr = param 0.0
  v1:ptr = param 1.0
  v2:i64 = param 2.0
  v3:i32 = trunc v2
  v4:i64 = ext.4s v3
  v5:i64 = mul v4, 4 nsw
  v6:ptr = ptradd v1, v5
  v7:i32 = load.4u v6 align 4 tag 3
  v8:i32 = load.4u v0 align 4 tag 3
  v9:i32 = add v8, v7 nsw
  store.4 v0, v9 align 4 tag 3
  v10:i64 = ext.4s v3
  v11:i64 = mul v10, 4
  v12:ptr = ptradd v1, v11
  v13:ptr = ptradd v12, 4
  v14:i32 = load.4u v13 align 4 tag 3
  v15:i32 = add v9, v14 nsw
  store.4 v0, v15 align 4 tag 3
  v16:ptr = ptradd v1, v11
  v17:ptr = ptradd v16, 8
  v18:i32 = load.4u v17 align 4 tag 3
  v19:i32 = add v15, v18 nsw
  store.4 v0, v19 align 4 tag 3
  ret
}
```

And after:

```rust
func @_Z3sumPiPKii %s0 {
b0:
  v0:ptr = param 0.0
  v1:ptr = param 1.0
  v2:i64 = param 2.0
  v3:i32 = trunc v2
  v4:i64 = ext.4s v3
  v5:i64 = mul v4, 4 nsw
  v6:ptr = ptradd v1, v5
  v7:i32 = load.4u v6 align 4 tag 3
  v8:i32 = load.4u v0 align 4 tag 3
  v9:i32 = add v8, v7 nsw
  store.4 v0, v9 align 4 tag 3
  v10:i64 = mul v4, 4
  v11:ptr = ptradd v1, v10
  v12:ptr = ptradd v11, 4
  v13:i32 = load.4u v12 align 4 tag 3
  v14:i32 = add v9, v13 nsw
  store.4 v0, v14 align 4 tag 3
  v15:ptr = ptradd v1, v10
  v16:ptr = ptradd v15, 8
  v17:i32 = load.4u v16 align 4 tag 3
  v18:i32 = add v14, v17 nsw
  store.4 v0, v18 align 4 tag 3
  ret
}
```

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for x86-64 and arm64.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-common-values`.

## Source

The pass is in [`src/vir/pass/common-values.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/common-values.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/common-values`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/common-values).
