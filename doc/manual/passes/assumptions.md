# `assumptions`

`assumptions` removes the branches that `__builtin_unreachable`, `__builtin_assume` and `[[assume]]` leave, after the simplifier has used what they say.

## Example

```cpp
unsigned eighth(unsigned x) {
  if (x % 8 != 0)
    __builtin_unreachable();
  return x / 8 * 8;
}
```

Compiled with `-O2`, the function looks like this in VIR before `assumptions` runs:

```rust hl_lines="7-9"
func @_Z6eighthj %s0 {
b0:
  v0:i64 = param 0.0
  v1:i32 = trunc v0
  v2:i32 = and v1, 7
  v3:i32 = icmp.ne v2, 0
  brif v3, b1, b2
b1 cold:
  trap unreachable
b2:
  v4:i32 = lshr v1, 3
  v5:i32 = mul v4, 8
  v6:i64 = ext.4u v5
  ret v6
}
```

And after:

```rust hl_lines="7"
func @_Z6eighthj %s0 {
b0:
  v0:i64 = param 0.0
  v1:i32 = trunc v0
  v2:i32 = and v1, 7
  v3:i32 = icmp.ne v2, 0
  br b1
b1:
  v4:i32 = lshr v1, 3
  v5:i32 = mul v4, 8
  v6:i64 = ext.4u v5
  ret v6
}
```

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-assumptions`.

## Source

The pass is in [`src/vir/pass/assumptions.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/assumptions.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/assumptions`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/assumptions).
