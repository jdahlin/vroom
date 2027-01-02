# `shift-counts`

`shift-counts` lets a shift read its count without converting it first. The processor only looks at the lowest bits of a count, so a mask that keeps those bits, as in `1 << (n & 31)`, isn't needed either.

## Example

```cpp
unsigned long mask(unsigned long x, int n) {
  return x >> n;
}
```

Compiled with `-O2`, the function looks like this in VIR before `shift-counts` runs:

```rust
func @_Z4maskmi %s0 {
b0:
  v0:i64 = param 0.0
  v1:i64 = param 1.0
  v2:i32 = trunc v1
  v3:i64 = ext.4s v2
  v4:i64 = lshr v0, v3
  ret v4
}
```

And after:

```rust
func @_Z4maskmi %s0 {
b0:
  v0:i64 = param 0.0
  v1:i64 = param 1.0
  v2:i32 = trunc v1
  v3:i64 = ext.4s v2
  v4:i64 = lshr v0, v1
  ret v4
}
```

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-shift-counts`.

## Source

The pass is in [`src/codegen/vir/shift-counts.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/shift-counts.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp).
