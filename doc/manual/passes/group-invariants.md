# `group-invariants`

`group-invariants` adds up the parts of a sum that a loop doesn't change by themselves. [`hoist-loop-values`](hoist-loop-values.md) can then do that part once.

## Example

```cpp
unsigned total(const unsigned *x, int n, unsigned a, unsigned b, unsigned c) {
  unsigned s = 0;
  for (int i = 0; i < n; i++)
    s ^= x[i] + a + b - c;
  return s;
}
```

Compiled with `-O1`, the function looks like this in VIR before `group-invariants` runs:

```rust hl_lines="23"
func @_Z5totalPKjijjj %s0 {
b0:
  v0:ptr = param 0.0
  v1:i64 = param 1.0
  v2:i64 = param 2.0
  v3:i64 = param 3.0
  v4:i64 = param 4.0
  v5:i32 = trunc v1
  v6:i32 = trunc v2
  v7:i32 = trunc v3
  v8:i32 = trunc v4
  br b1(0, 0)
b1(v9:i32, v10:i32):
  v11:i32 = icmp.slt v10, v5
  brif v11, b2, b3
b2:
  v12:i64 = ext.4s v10
  v13:i64 = mul v12, 4 nsw
  v14:ptr = ptradd v0, v13
  v15:i32 = load.4u v14 align 4 tag 3
  v16:i32 = add v15, v6
  v17:i32 = add v16, v7
  v18:i32 = sub v17, v8
  v19:i32 = xor v9, v18
  v20:i32 = add v10, 1 nsw
  br b1(v19, v20) finite
b3:
  v21:i64 = ext.4u v9
  ret v21
}
```

And after:

```rust hl_lines="22"
func @_Z5totalPKjijjj %s0 {
b0:
  v0:ptr = param 0.0
  v1:i64 = param 1.0
  v2:i64 = param 2.0
  v3:i64 = param 3.0
  v4:i64 = param 4.0
  v5:i32 = trunc v1
  v6:i32 = trunc v2
  v7:i32 = trunc v3
  v8:i32 = trunc v4
  br b1(0, 0)
b1(v9:i32, v10:i32):
  v11:i32 = icmp.slt v10, v5
  brif v11, b2, b3
b2:
  v12:i64 = ext.4s v10
  v13:i64 = mul v12, 4 nsw
  v14:ptr = ptradd v0, v13
  v15:i32 = load.4u v14 align 4 tag 3
  v16:i32 = add v6, v7
  v17:i32 = sub v16, v8
  v18:i32 = add v15, v17
  v19:i32 = xor v9, v18
  v20:i32 = add v10, 1 nsw
  br b1(v19, v20) finite
b3:
  v21:i64 = ext.4u v9
  ret v21
}
```

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-group-invariants`.

## Source

The pass is in [`src/vir/pass/group-invariants.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/group-invariants.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/group-invariants`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/group-invariants).
