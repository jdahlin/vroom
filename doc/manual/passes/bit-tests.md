# `bit-tests`

`bit-tests` tests a bit whose number isn't a constant by shifting it down to the lowest place. The usual way to write such a test, `set & 1 << k`, needs a register for the 1. This is how `std::vector<bool>` and `std::bitset` read an element.

## Example

```cpp
int pick(unsigned set, int k, int a, int b) {
  return set & 1u << k ? a : b;
}
```

Compiled with `-O2` for arm64, the function looks like this in VIR before `bit-tests` runs:

```rust hl_lines="11 12 13"
func @_Z4pickjiii %s0 {
b0:
  v0:i64 = param 0.0
  v1:i64 = param 1.0
  v2:i64 = param 2.0
  v3:i64 = param 3.0
  v4:i32 = trunc v0
  v5:i32 = trunc v1
  v6:i32 = trunc v2
  v7:i32 = trunc v3
  v8:i32 = shl 1, v1
  v9:i32 = and v4, v8
  v10:i32 = icmp.ne v9, 0
  v11:i32 = select v10, v6, v7
  v12:i64 = ext.4u v11
  ret v12
}
```

And after:

```rust hl_lines="10 11"
func @_Z4pickjiii %s0 {
b0:
  v0:i64 = param 0.0
  v1:i64 = param 1.0
  v2:i64 = param 2.0
  v3:i64 = param 3.0
  v4:i32 = trunc v0
  v5:i32 = trunc v2
  v6:i32 = trunc v3
  v7:i32 = lshr v4, v1
  v8:i32 = and v7, 1
  v9:i32 = select v8, v5, v6
  v10:i64 = ext.4u v9
  ret v10
}
```

## Notes

A branch on the lowest bit is one instruction on arm64, `tbz` or `tbnz`. When the code also uses `1 << k` for something else, such as setting the bit, the test stays as it was.

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works only for arm64.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-bit-tests`.

## Source

The pass is in [`src/vir/pass/bit-tests.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/bit-tests.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/bit-tests`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/bit-tests).
