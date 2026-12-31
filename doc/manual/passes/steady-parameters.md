# `steady-parameters`

`steady-parameters` finds loop variables that every round leaves with the value they had, and makes them constants. It looks at all of them together, because one alone often doesn't show it.

## Example

```cpp
int steady(int n) {
  int j = 1, k = 2;
  for (int i = 0; i < n; i++) {
    j = j * (k - j);
    k = k * j;
  }
  return j + 10 * k;
}
```

Compiled with `-O2`, the function looks like this in VIR before `steady-parameters` runs:

```rust hl_lines="5-6 10-12 14 16-17"
func @_Z6steadyi %s0 {
b0:
  v0:i64 = param 0.0
  v1:i32 = trunc v0
  br b1(1, 2, 0)
b1(v2:i32, v3:i32, v4:i32):
  v5:i32 = icmp.slt v4, v1
  brif v5, b2, b3
b2:
  v6:i32 = sub v3, v2 nsw
  v7:i32 = mul v2, v6 nsw
  v8:i32 = mul v3, v7 nsw
  v9:i32 = add v4, 1 nsw
  br b1(v7, v8, v9) finite
b3:
  v10:i32 = mul v3, 10 nsw
  v11:i32 = add v2, v10 nsw
  v12:i64 = ext.4u v11
  ret v12
}
```

And after:

```rust hl_lines="5-6 11 13-14"
func @_Z6steadyi %s0 {
b0:
  v0:i64 = param 0.0
  v1:i32 = trunc v0
  br b1(0)
b1(v2:i32):
  v3:i32 = icmp.slt v2, v1
  brif v3, b2, b3
b2:
  v4:i32 = add v2, 1 nsw
  br b1(v4) finite
b3:
  v5:i32 = mul 2, 10 nsw
  v6:i32 = add 1, v5 nsw
  v7:i64 = ext.4u v6
  ret v7
}
```

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-steady-parameters`.

## Source

The pass is in [`src/vir/pass/steady-parameters.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/steady-parameters.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/steady-parameters`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/steady-parameters).
