# `dead-branches`

`dead-branches` removes a branch when both its ways do nothing and meet again with the same values. A condition whose result nobody reads leaves such branches.

## Example

```cpp
int next(int c) {
  bool letter = c >= 'a' && c <= 'z';
  (void)letter;
  return c + 1;
}

int assumed(int x) {
  if (x < 0)
    __builtin_unreachable();
  return x;
}
```

Compiled with `-O2`, `next` looks like this in VIR before `dead-branches` runs:

```rust hl_lines="5-6 8-12"
func @_Z4nexti %s0 {
b0:
  v0:i64 = param 0.0
  v1:i32 = trunc v0
  v2:i32 = icmp.sge v1, 97
  brif v2, b1, b2
b1:
  v3:i32 = icmp.sle v1, 122
  br b3(v3)
b2:
  br b3(0)
b3(v4:i32):
  v5:i32 = add v1, 1 nsw
  v6:i64 = ext.4u v5
  ret v6
}
```

And after:

```rust hl_lines="5"
func @_Z4nexti %s0 {
b0:
  v0:i64 = param 0.0
  v1:i32 = trunc v0
  br b1
b1:
  v2:i32 = add v1, 1 nsw
  v3:i64 = ext.4u v2
  ret v3
}
```

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-dead-branches`.

## Source

The pass is in [`src/vir/pass/dead-branches.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/dead-branches.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/dead-branches`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/dead-branches).
