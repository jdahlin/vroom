# `multiply-steps`

`multiply-steps` multiplies by a constant with two shorter instructions, such as an `lea` and a shift. A multiplication takes three cycles and each of those takes one.

## Example

```cpp
long f(long x) {
  return x * 45;
}
```

Compiled with `-O2`, the function looks like this in VIR before `multiply-steps` runs:

```rust hl_lines="4"
func @_Z1fl %s0 {
b0:
  v0:i64 = param 0.0
  v1:i64 = mul v0, 45 nsw
  ret v1
}
```

And after:

```rust hl_lines="4-5"
func @_Z1fl %s0 {
b0:
  v0:i64 = param 0.0
  v1:i64 = mul v0, 5
  v2:i64 = mul v1, 9
  ret v2
}
```

## Notes

`-Oz` keeps the multiplication, which is shorter.

## When it runs

It runs at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast` and `-Os`, but not at `-Oz`. It works for x86-64.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-multiply-steps`.

## Source

The pass is in [`src/vir/pass/multiply-steps.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/multiply-steps.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/multiply-steps`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/multiply-steps).
