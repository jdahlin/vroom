# `constant-division`

`constant-division` replaces a division or remainder by a constant with a multiplication and shifts. A division instruction takes 10 to 40 cycles, and the product about 4.

## Example

```cpp
long dozens(long x) {
  return x / 24;
}
```

Compiled with `-O2`, the function looks like this in VIR before `constant-division` runs:

```rust hl_lines="4"
func @_Z6dozensl %s0 {
b0:
  v0:i64 = param 0.0
  v1:i64 = sdiv v0, 24
  ret v1
}
```

And after:

```rust hl_lines="4-7"
func @_Z6dozensl %s0 {
b0:
  v0:i64 = param 0.0
  v1:i64 = smulhi v0, 6148914691236517206
  v2:i64 = ashr v1, 3
  v3:i64 = lshr v0, 63
  v4:i64 = add v2, v3
  ret v4
}
```

## Notes

`a / b` and `a % b` with the same operands share one division, whatever `b` is.

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-constant-division`.

## Source

The pass is in [`src/vir/pass/constant-division.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/constant-division.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/constant-division`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/constant-division).
