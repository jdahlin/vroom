# `hoist-loop-values`

`hoist-loop-values` computes a value once in front of a loop when the loop computes the same value every round.

## Example

```cpp
void scale(double *a, int n, double x, double y) {
  for (int i = 0; i < n; i++)
    a[i] = a[i] * (x / y);
}
```

Compiled with `-O1`, the function looks like this in VIR before `hoist-loop-values` runs:

```rust hl_lines="17"
func @_Z5scalePdidd %s0 {
b0:
  v0:ptr = param 0.0
  v1:i64 = param 1.0
  v2:f64 = param 2.0
  v3:f64 = param 3.0
  v4:i32 = trunc v1
  br b1(0)
b1(v5:i32):
  v6:i32 = icmp.slt v5, v4
  brif v6, b2, b3
b2:
  v7:i64 = ext.4s v5
  v8:i64 = mul v7, 8 nsw
  v9:ptr = ptradd v0, v8
  v10:f64 = load.8 v9 align 8 tag 7
  v11:f64 = fdiv v2, v3
  v12:f64 = fmul v10, v11
  v13:ptr = ptradd v0, v8
  store.8 v13, v12 align 8 tag 7
  v14:i32 = add v5, 1 nsw
  br b1(v14) finite
b3:
  ret
}
```

And after:

```rust hl_lines="8"
func @_Z5scalePdidd %s0 {
b0:
  v0:ptr = param 0.0
  v1:i64 = param 1.0
  v2:f64 = param 2.0
  v3:f64 = param 3.0
  v4:i32 = trunc v1
  v5:f64 = fdiv v2, v3
  br b1(0)
b1(v6:i32):
  v7:i32 = icmp.slt v6, v4
  brif v7, b2, b3
b2:
  v8:i64 = ext.4s v6
  v9:i64 = mul v8, 8 nsw
  v10:ptr = ptradd v0, v9
  v11:f64 = load.8 v10 align 8 tag 7
  v12:f64 = fmul v11, v5
  v13:ptr = ptradd v0, v9
  store.8 v13, v12 align 8 tag 7
  v14:i32 = add v6, 1 nsw
  br b1(v14) finite
b3:
  ret
}
```

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

It runs more than once, and each place in the pipeline has a name of its own: `hoist-loop-values` and `hoist-loop-values-again`. [The order of the passes](../passes.md#order) shows each of them in its place.

To turn it off, use [`-fno-hoist-loop-values`](../options/other-optimizations.md).

## Source

The pass is in [`src/vir/pass/hoist-loop-values.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/hoist-loop-values.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/hoist-loop-values`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/hoist-loop-values).
