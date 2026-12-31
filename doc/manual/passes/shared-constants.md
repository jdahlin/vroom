# `shared-constants`

`shared-constants` loads a floating-point constant once when a block uses it more than once.

## Example

```cpp
struct Two { double a, b; };

Two scale(double a, double b) {
  return {a * 1.25, b * 1.25};
}
```

Compiled with `-O2`, the function looks like this in VIR before `shared-constants` runs:

```rust hl_lines="5-6"
func @_Z5scaledd %s0 {
b0:
  v0:f64 = param 0.0
  v1:f64 = param 1.0
  v2:f64 = fmul v0, 0x1.4p+0
  v3:f64 = fmul v1, 0x1.4p+0
  ret v2, v3
}
```

And after:

```rust hl_lines="5-7"
func @_Z5scaledd %s0 {
b0:
  v0:f64 = param 0.0
  v1:f64 = param 1.0
  v2:f64 = bitcast 4608308318706860032
  v3:f64 = fmul v0, v2
  v4:f64 = fmul v1, v2
  ret v3, v4
}
```

## Notes

It shares at most six at a time, and not across a call.

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-shared-constants`.

## Source

The pass is in [`src/vir/pass/shared-constants.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/shared-constants.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/shared-constants`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/shared-constants).
