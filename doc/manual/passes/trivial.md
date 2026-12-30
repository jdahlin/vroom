# `trivial`

`trivial` removes a block parameter that always gets the same value. Other passes, `promote` most of all, leave such parameters where paths join.

## Example

```cpp
#include <algorithm>

int clamp(int x) {
  return std::clamp(x, 0, 255);
}
```

Compiled with `-O2`, the function looks like this in VIR before `trivial`, which runs here as `trivial-again`, does its work:

```rust hl_lines="14-15"
func @_Z5clampi %s0 {
b0:
  v0:i64 = param 0.0
  v1:i32 = trunc v0
  v2:i32 = trunc v0
  v3:i32 = icmp.slt v1, 0
  v4:i32 = select v3, 0, v2
  v5:i32 = icmp.sgt v4, 255
  v6:i64 = ext.4u 255:i32
  v7:i64 = ext.4u 0:i32
  v8:i64 = ext.4u v2
  v9:i64 = select v3, v7, v8
  v10:i64 = select v5, v6, v9
  br b1(v10)
b1(v11:i64):
  ret v11
}
```

And after:

```rust hl_lines="14-15"
func @_Z5clampi %s0 {
b0:
  v0:i64 = param 0.0
  v1:i32 = trunc v0
  v2:i32 = trunc v0
  v3:i32 = icmp.slt v1, 0
  v4:i32 = select v3, 0, v2
  v5:i32 = icmp.sgt v4, 255
  v6:i64 = ext.4u 255:i32
  v7:i64 = ext.4u 0:i32
  v8:i64 = ext.4u v2
  v9:i64 = select v3, v7, v8
  v10:i64 = select v5, v6, v9
  br b1
b1:
  ret v10
}
```

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

It runs more than once, and each place in the pipeline has a name of its own: `trivial-promoted`, `trivial-again`, `trivial-recursion`, `trivial-sunk`, and `trivial-joined`. [The order of the passes](../passes.md#order) shows each of them in its place.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-trivial-promoted,-trivial-again,-trivial-recursion,-trivial-sunk,-trivial-joined`.

## Source

The pass is in [`src/vir/pass/trivial-parameters.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/trivial-parameters.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/trivial`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/trivial).
