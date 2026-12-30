# `condition-merge`

`condition-merge` makes one branch of two that share a destination, as `a && b` and `a || b` do. Both conditions are computed, and the processor has one branch less to predict.

## Example

```c
int both(int a, int b) {
  if (a > 0 && b > 0)
    return 1;
  return 2;
}
```

Compiled as C with `-O2`, the function looks like this in VIR before `condition-merge` runs:

```rust hl_lines="8-9"
func @both %s0 {
b0:
  v0:i64 = param 0.0
  v1:i64 = param 1.0
  v2:i32 = trunc v0
  v3:i32 = trunc v1
  v4:i32 = icmp.sle v2, 0
  brif v4, b3, b1
b1:
  v5:i32 = icmp.sle v3, 0
  brif v5, b3, b2
b2:
  br b4(1)
b3:
  br b4(2)
b4(v6:i64):
  ret v6
}
```

And after:

```rust hl_lines="9"
func @both %s0 {
b0:
  v0:i64 = param 0.0
  v1:i64 = param 1.0
  v2:i32 = trunc v0
  v3:i32 = trunc v1
  v4:i32 = icmp.sle v2, 0
  v5:i32 = icmp.sle v3, 0
  v6:i32 = or v4, v5
  brif v6, b2, b1
b1:
  br b3(1)
b2:
  br b3(2)
b3(v7:i64):
  ret v7
}
```

## Notes

On arm64, the second comparison becomes a `ccmp`. The example is C; `v++` keeps both branches when the same code is C++.

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-condition-merge`.

## Source

The pass is in [`src/vir/pass/condition-merge.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/condition-merge.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/condition-merge`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/condition-merge).
