# `search-loops`

`search-loops` compares two vectors of elements a round in a loop that looks for the first match.

## Example

```cpp
long find(const int *a, long n, int key) {
  long i;
  for (i = 0; i < n; i++)
    if (a[i] == key)
      break;
  return i;
}
```

Compiled with `-O2`, the function looks like this in VIR before `search-loops` runs:

```rust
func @_Z4findPKili %s0 {
b0:
  v0:ptr = param 0.0
  v1:i64 = param 1.0
  v2:i64 = param 2.0
  v3:i32 = trunc v2
  br b1(0)
b1(v4:i64):
  v5:i32 = icmp.slt v4, v1
  brif v5, b2, b5
b2:
  v6:i64 = mul v4, 4 nsw
  v7:ptr = ptradd v0, v6
  v8:i32 = load.4u v7 align 4 tag 3
  v9:i32 = icmp.eq v8, v3
  brif v9, b3, b4
b3:
  br b5
b4:
  v10:i64 = add v4, 1 nsw
  br b1(v10) finite
b5:
  ret v4
}
```

And after:

```rust hl_lines="8-50"
func @_Z4findPKili %s0 {
b0:
  v0:ptr = param 0.0
  v1:i64 = param 1.0
  v2:i64 = param 2.0
  v3:i32 = trunc v2
  br b1(0)
b1(v4:i64):
  v5:i32 = icmp.slt v4, v1
  brif v5, b2, b10
b2:
  v6:i64 = mul v4, 4 nsw
  v7:ptr = ptradd v0, v6
  v8:i64 = p2i v7
  v9:i64 = and v8, 31
  v10:i32 = icmp.eq v9, 0
  brif v10, b3, b8
b3:
  v11:i32x4 = vsplat v3
  v12:i64 = sub v1, v4
  br b4(v4, v12)
b4(v13:i64, v14:i64):
  v15:i32 = icmp.ult v14, 8
  brif v15, b6, b5
b5:
  v16:i64 = mul v13, 4 nsw
  v17:ptr = ptradd v0, v16
  v18:i32x4 = load.4 v17 align 4
  v19:ptr = ptradd v17, 16
  v20:i32x4 = load.4 v19 align 4
  v21:i32x4 = vicmp.eq v18, v11
  v22:i32x4 = vicmp.eq v20, v11
  v23:i32x4 = or v21, v22
  v24:i32 = vreduce v23
  v25:i32 = icmp.ne v24, 0
  brif v25, b6, b7
b6:
  br b11(v13)
b7:
  v26:i64 = add v13, 8
  v27:i64 = sub v14, 8
  br b4(v26, v27)
b8:
  v28:i32 = load.4u v7 align 4 tag 3
  v29:i32 = icmp.eq v28, v3
  brif v29, b10, b9
b9:
  v30:i64 = add v4, 1 nsw
  br b1(v30)
b10:
  ; ... 18 more lines
```

## Notes

The loop may stop before the end of the array, so the pass only reads whole aligned vectors. Those can't cross into a page that isn't there.

## When it runs

It runs at `-O2`, `-O3`, `-Ofast` and `-Os`, but not at `-Oz`. It works for every architecture.

To turn it off, use [`-fno-vectorize`](../options/vectorize.md).

## Source

The pass is in [`src/vir/pass/search-loops.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/search-loops.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/search-loops`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/search-loops).
