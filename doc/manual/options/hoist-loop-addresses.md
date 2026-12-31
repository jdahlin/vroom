# Same address computed in every round: `-fno-hoist-loop-addresses`

A loop often adds the same two parts of an address in each round. `v++` adds them once, before the loop. `-fno-hoist-loop-addresses` leaves that inside.

```cpp
double column(int n, const double (*a)[2000], const double *y) {
  double s = 0;
  for (int i = 0; i < n; i++)
    for (int j = 0; j < 2000; j++)
      s += a[j][i] * y[j];
  return s;
}
```

This is the loop at `-O1`. It's written in [VIR](../vir/index.md), the form in which `v++` optimizes:

```rust hl_lines="2"
b3(v7:i64, v8:f64):
  v9:ptr = ptradd v1, v7
  br b4(0, 0, v8)
b4(v10:i64, v11:i64, v12:f64):
  v13:ptr = ptradd v9, v10
  v14:f64 = load.8 v13 align 8 tag 7
  v15:ptr = ptradd v2, v11
  v16:f64 = load.8 v15 align 8 tag 7
  v17:f64 = fmul v14, v16
  v18:f64 = fadd v12, v17
  v19:i64 = add v10, 16000
  v20:i64 = add v11, 8
  v21:i32 = icmp.slt v19, 32000000
  brif v21, b5, b6
```

The inner loop walks down one column of a table. With `-fno-hoist-loop-addresses`, it does one more addition:

```rust hl_lines="5"
b3(v7:f64, v8:i64):
  br b4(0, 0, v7)
b4(v9:i64, v10:i64, v11:f64):
  v12:ptr = ptradd v1, v9
  v13:ptr = ptradd v12, v8
  v14:f64 = load.8 v13 align 8 tag 7
  v15:ptr = ptradd v2, v10
  v16:f64 = load.8 v15 align 8 tag 7
  v17:f64 = fmul v14, v16
  v18:f64 = fadd v11, v17
  v19:i64 = add v9, 16000
  v20:i64 = add v10, 8
  v21:i32 = icmp.slt v19, 32000000
  brif v21, b5, b6
```

## When to use it

The step is on at every level from `-O1`. Turn it off to find out whether it's the reason for a problem. If your program goes wrong with optimization and works with this option, [report it](../problems.md) and say so.

Only `v++` has this option, so don't leave it in a build that also uses other compilers.

[`hoist-loop-addresses`](../passes/hoist-loop-addresses.md) shows what happens inside the optimizer.
