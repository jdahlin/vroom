# `math-calls`

`math-calls` computes `sqrt`, `fmin`, `fmax`, `fabs` and `abs` in place of calling the C library.

## Example

```cpp
#include <math.h>

double larger(double a, double b) {
  return fmax(a, b);
}
```

Compiled with `-O2`, the function looks like this in VIR before `math-calls` runs:

```rust hl_lines="5"
func @_Z6largerdd %s0 {
b0:
  v0:f64 = param 0.0
  v1:f64 = param 1.0
  v2:f64 = call @fmax %s0 (v0, v1) const
  ret v2
}
```

And after:

```rust hl_lines="5-8"
func @_Z6largerdd %s0 {
b0:
  v0:f64 = param 0.0
  v1:f64 = param 1.0
  v2:i32 = fcmp.ogt v1, v0
  v3:f64 = select v2, v1, v0
  v4:i32 = fcmp.une v0, v0
  v5:f64 = select v4, v1, v3
  ret v5
}
```

## Notes

`sqrt` sets `errno` for a negative argument, so the call stays on a path of its own for that case. With `-fno-math-errno`, only the instruction is left. At `-O0`, `sqrt` is the call alone.

On arm64, `fmin` and `fmax` are one instruction each, [`fmin` or `fmax` with `number`](../vir/instructions/floating-point.md#fmin-and-fmax). `floor`, `ceil`, `trunc`, `round`, `roundeven`, `rint` and `nearbyint` are one [`fround`](../vir/instructions/floating-point.md#fround) each.

## When it runs

It runs at every level. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-math-calls`.

## Source

The pass is in [`src/vir/pass/math-calls.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/math-calls.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/math-calls`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/math-calls).
