# `carry-placement`

`carry-placement` moves the test for a carry to right behind the addition that made it. The code generator can then read the processor's carry flag.

## Example

```cpp
unsigned __int128 add(unsigned __int128 a, unsigned __int128 b) {
  return a + b;
}
```

Compiled with `-O2`, the function looks like this in VIR before `carry-placement` runs:

```rust hl_lines="9"
func @_Z3addoo %s0 {
b0:
  v0:i64 = param 0.0
  v1:i64 = param 0.1
  v2:i64 = param 1.0
  v3:i64 = param 1.1
  v4:i64 = add v0, v2
  v5:i64 = add v1, v3
  v6:i32 = icmp.ult v4, v0
  v7:i64 = ext.4u v6
  v8:i64 = add v5, v7
  ret v4, v8
}
```

And after:

```rust hl_lines="8"
func @_Z3addoo %s0 {
b0:
  v0:i64 = param 0.0
  v1:i64 = param 0.1
  v2:i64 = param 1.0
  v3:i64 = param 1.1
  v4:i64 = add v0, v2
  v5:i32 = icmp.ult v4, v0
  v6:i64 = add v1, v3
  v7:i64 = ext.4u v5
  v8:i64 = add v6, v7
  ret v4, v8
}
```

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

To turn it off, use [`-fno-carry-flags`](../options/other-optimizations.md).

## Source

The pass is in [`src/vir/pass/carry-placement.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/carry-placement.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/carry-placement`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/carry-placement).
