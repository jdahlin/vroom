# `early-returns`

`early-returns` returns right away instead of jumping to a block that only returns.

## Example

```cpp
int slow(int);

long third(long a, long n) {
  long r = a;
  if (n != 0)
    r = slow(a) + n;
  return r;
}
```

Compiled with `-O2`, the function looks like this in VIR before `early-returns` runs:

```rust hl_lines="8 14 15 16"
func @_Z5thirdll %s0 {
b0:
  v0:i64 = param 0.0
  v1:i64 = param 1.0
  v2:i32 = icmp.ne v1, 0
  brif v2, b2, b1
b1:
  br b3(v0)
b2:
  v3:i64 = call @_Z4slowi %s1 (v0)
  v4:i32 = trunc v3
  v5:i64 = ext.4s v4
  v6:i64 = add v5, v1 nsw
  br b3(v6)
b3(v7:i64):
  ret v7
}
```

And after:

```rust hl_lines="8 14"
func @_Z5thirdll %s0 {
b0:
  v0:i64 = param 0.0
  v1:i64 = param 1.0
  v2:i32 = icmp.ne v1, 0
  brif v2, b2, b1
b1:
  ret v0
b2:
  v3:i64 = call @_Z4slowi %s1 (v0)
  v4:i32 = trunc v3
  v5:i64 = ext.4s v4
  v6:i64 = add v5, v1 nsw
  ret v6
}
```

## Notes

A path that finishes early then needs no stack frame. The frame is made where the real work begins.

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-early-returns`.

## Source

The pass is in [`src/vir/pass/early-returns.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/early-returns.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/early-returns`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/early-returns).
