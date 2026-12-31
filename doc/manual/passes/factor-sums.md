# `factor-sums`

`factor-sums` changes `a * k + b * k` into `(a + b) * k`, which saves a multiplication.

## Example

```cpp
int total(int a, int b, int c) {
  return a * 37 + b * 37 + c * 37;
}
```

Compiled with `-O2`, the function looks like this in VIR before `factor-sums` runs:

```rust hl_lines="9-13"
func @_Z5totaliii %s0 {
b0:
  v0:i64 = param 0.0
  v1:i64 = param 1.0
  v2:i64 = param 2.0
  v3:i32 = trunc v0
  v4:i32 = trunc v1
  v5:i32 = trunc v2
  v6:i32 = mul v3, 37 nsw
  v7:i32 = mul v4, 37 nsw
  v8:i32 = add v6, v7 nsw
  v9:i32 = mul v5, 37 nsw
  v10:i32 = add v8, v9 nsw
  v11:i64 = ext.4u v10
  ret v11
}
```

And after:

```rust hl_lines="9-11"
func @_Z5totaliii %s0 {
b0:
  v0:i64 = param 0.0
  v1:i64 = param 1.0
  v2:i64 = param 2.0
  v3:i32 = trunc v0
  v4:i32 = trunc v1
  v5:i32 = trunc v2
  v6:i32 = add v5, v4
  v7:i32 = add v6, v3
  v8:i32 = mul v7, 37
  v9:i64 = ext.4u v8
  ret v9
}
```

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-factor-sums`.

## Source

The pass is in [`src/vir/pass/factor-sums.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/factor-sums.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/factor-sums`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/factor-sums).
