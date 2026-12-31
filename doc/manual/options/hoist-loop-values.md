# Same result computed in every round: `-fno-hoist-loop-values`

When a loop computes the same thing in every round, `v++` moves that to the front of the loop. `-fno-hoist-loop-values` leaves it inside.

```cpp
void scale(double *v, int n, double x, double y) {
  for (int i = 0; i < n; i++)
    v[i] = v[i] * (x / y);
}
```

This is the loop at `-O1`, with the lines just before it. It's written in [VIR](../vir/index.md), the form in which `v++` optimizes:

```rust hl_lines="2"
b2:
  v8:f64 = fdiv v2, v3
  br b3(0)
b3(v9:i64):
  v10:ptr = ptradd v0, v9
  v11:f64 = load.8 v10 align 8 tag 7
  v12:f64 = fmul v8, v11
  v13:ptr = ptradd v0, v9
  store.8 v13, v12 align 8 tag 7
  v14:i64 = add v9, 8
  v15:i32 = icmp.slt v14, v6
  brif v15, b4, b5
```

The division happens once. With `-fno-hoist-loop-values`, it's in the loop, and a division is slow:

```rust hl_lines="4"
b2:
  br b3(0)
b3(v8:i64):
  v9:f64 = fdiv v2, v3
  v10:ptr = ptradd v0, v8
  v11:f64 = load.8 v10 align 8 tag 7
  v12:f64 = fmul v9, v11
  v13:ptr = ptradd v0, v8
  store.8 v13, v12 align 8 tag 7
  v14:i64 = add v8, 8
  v15:i32 = icmp.slt v14, v6
  brif v15, b4, b5
```

## When to use it

The step is on at every level from `-O1`. Turn it off to find out whether it's the reason for a problem. If your program goes wrong with optimization and works with this option, [report it](../problems.md) and say so.

Only `v++` has this option, so don't leave it in a build that also uses other compilers.

[`hoist-loop-values`](../passes/hoist-loop-values.md) shows what happens inside the optimizer.
