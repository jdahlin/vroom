# `switch-values`

`switch-values` replaces a `switch` that only picks a value. It computes the value when there's a pattern, and otherwise loads it from a table.

## Example

```cpp
int days(int month) {
  switch (month) {
  case 1: return 31;
  case 2: return 28;
  case 3: return 31;
  case 4: return 30;
  case 5: return 31;
  case 6: return 30;
  }
  return 0;
}
```

Compiled with `-O2`, the function looks like this in VIR before `switch-values` runs:

```rust hl_lines="5-17"
func @_Z4daysi %s0 {
b0:
  v0:i64 = param 0.0
  v1:i32 = trunc v0
  switch v1, b7 [1: b1, 2: b2, 3: b3, 4: b4, 5: b5, 6: b6]
b1:
  ret 31:i64
b2:
  ret 28:i64
b3:
  ret 31:i64
b4:
  ret 30:i64
b5:
  ret 31:i64
b6:
  ret 30:i64
b7:
  ret 0:i64
}
```

And after:

```rust hl_lines="5-7 10-16"
func @_Z4daysi %s0 {
b0:
  v0:i64 = param 0.0
  v1:i32 = trunc v0
  v2:i32 = add v1, -1
  v3:i32 = icmp.ule v2, 5
  brif v3, b2, b1
b1:
  ret 0:i64
b2:
  v4:i32 = shl v2, 1
  v5:i32 = lshr 2995, v4
  v6:i32 = and v5, 3
  v7:i64 = ext.4u v6
  v8:i64 = add v7, 28
  ret v8
}
```

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-switch-values`.

## Source

The pass is in [`src/vir/pass/switch-values.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/switch-values.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/switch-values`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/switch-values).
