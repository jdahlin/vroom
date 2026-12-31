# `const-calls`

`const-calls` makes a call once when its result depends on nothing but its arguments. It knows `floor`, `ceil` and `trunc`, and takes your word for functions that you declare `__attribute__((const))`.

## Example

```cpp
#include <math.h>

double wrap(double x) {
  return (x - floor(x)) * floor(x);
}
```

Compiled with `-O2`, the function looks like this in VIR before `const-calls` runs:

```rust hl_lines="6"
func @_Z4wrapd %s0 {
b0:
  v0:f64 = param 0.0
  v1:f64 = call @floor %s0 (v0) const
  v2:f64 = fsub v0, v1
  v3:f64 = call @floor %s0 (v0) const
  v4:f64 = fmul v2, v3
  ret v4
}
```

And after:

```rust
func @_Z4wrapd %s0 {
b0:
  v0:f64 = param 0.0
  v1:f64 = call @floor %s0 (v0) const
  v2:f64 = fsub v0, v1
  v3:f64 = fmul v2, v1
  ret v3
}
```

## Notes

A call with a constant argument becomes its value, and `pow(x, 1)` becomes `x`.

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-const-calls`.

## Source

The pass is in [`src/vir/pass/const-calls.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/const-calls.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/const-calls`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/const-calls).
