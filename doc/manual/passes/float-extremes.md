# `float-extremes`

`float-extremes` computes the smaller or larger of two floating-point numbers with one instruction (`minss` or `maxss`) instead of a comparison followed by a choice.

## Example

```cpp
float smaller(float a, float b) {
  return a < b ? a : b;
}
```

Compiled with `-O2`, the function looks like this in VIR before `float-extremes` runs:

```rust hl_lines="5-6"
func @_Z7smallerff %s0 {
b0:
  v0:f32 = param 0.0
  v1:f32 = param 1.0
  v2:i32 = fcmp.olt v0, v1
  v3:f32 = select v2, v0, v1
  ret v3
}
```

And after:

```rust hl_lines="5"
func @_Z7smallerff %s0 {
b0:
  v0:f32 = param 0.0
  v1:f32 = param 1.0
  v2:f32 = fmin v0, v1
  ret v2
}
```

## Notes

`a <= b ? a : b` isn't the same thing: it gives another result for two zeros of different sign, so it keeps the comparison.

## When it runs

It runs at every level. It works for x86-64.

It runs more than once, and each place in the pipeline has a name of its own: `float-extremes` and `float-extremes-below`. [The order of the passes](../passes.md#order) shows each of them in its place.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-float-extremes,-float-extremes-below`.

## Source

The pass is in [`src/vir/pass/float-extremes.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/float-extremes.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/float-extremes`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/float-extremes).
