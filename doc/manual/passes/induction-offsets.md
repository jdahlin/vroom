# `induction-offsets`

`induction-offsets` counts in bytes instead of in elements when a loop uses its counter to index with. The multiplication by the element's size goes away.

## Example

```cpp
struct Row { int v[6]; };

int first(const Row *rows, long n) {
  int s = 0;
  for (long i = 0; i < n; i++)
    s += rows[i].v[0];
  return s;
}
```

Compiled with `-O1`, the function looks like this in VIR before `induction-offsets` runs:

```rust hl_lines="5-6 10 15"
func @_Z5firstPK3Rowl %s0 {
b0:
  v0:ptr = param 0.0
  v1:i64 = param 1.0
  br b1(0, 0)
b1(v2:i32, v3:i64):
  v4:i32 = icmp.slt v3, v1
  brif v4, b2, b3
b2:
  v5:i64 = mul v3, 24 nsw
  v6:ptr = ptradd v0, v5
  v7:i32 = load.4u v6 align 4 tag 3
  v8:i32 = add v2, v7 nsw
  v9:i64 = add v3, 1 nsw
  br b1(v8, v9) finite
b3:
  v10:i64 = ext.4u v2
  ret v10
}
```

And after:

```rust hl_lines="5-6 14-15"
func @_Z5firstPK3Rowl %s0 {
b0:
  v0:ptr = param 0.0
  v1:i64 = param 1.0
  br b1(0, 0, 0)
b1(v2:i32, v3:i64, v4:i64):
  v5:i32 = icmp.slt v3, v1
  brif v5, b2, b3
b2:
  v6:ptr = ptradd v0, v4
  v7:i32 = load.4u v6 align 4 tag 3
  v8:i32 = add v2, v7 nsw
  v9:i64 = add v3, 1 nsw
  v10:i64 = add v4, 24
  br b1(v8, v9, v10) finite
b3:
  v11:i64 = ext.4u v2
  ret v11
}
```

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-induction-offsets`.

## Source

The pass is in [`src/vir/pass/induction-offsets.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/induction-offsets.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/induction-offsets`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/induction-offsets).
