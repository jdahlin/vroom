# Same value read in every round: `-fno-hoist-loop-loads`

When nothing in a loop can change a value in memory, `v++` reads it once, before the loop. `-fno-hoist-loop-loads` turns off the step that does this, and what follows from it.

```cpp
struct Image { int width, scale; };

void brighten(const Image *image, float *v, int n) {
  for (int i = 0; i < n; i++)
    v[i] = v[i] * image->scale;
}
```

This is the loop at `-O1`, with the lines just before it. It's written in [VIR](../vir/index.md), the form in which `v++` optimizes:

```rust hl_lines="4"
b2:
  v5:ptr = ptradd v0, 4
  v6:i32 = load.4u v5 align 4 tag 3
  v7:f32 = s2f v6
  v8:i64 = ext.4s v3
  v9:i64 = mul v8, 4
  br b3(0)
b3(v10:i64):
  v11:ptr = ptradd v1, v10
  v12:f32 = load.4 v11 align 4 tag 6
  v13:f32 = fmul v7, v12
  v14:ptr = ptradd v1, v10
  store.4 v14, v13 align 4 tag 6
  v15:i64 = add v10, 4
  v16:i32 = icmp.slt v15, v9
  brif v16, b4, b5
```

Both the read and the conversion to `float` are done before the loop. With `-fno-hoist-loop-loads`, the conversion stays inside. Another step of the optimizer still moves the read:

```rust hl_lines="8"
b2:
  v5:i64 = ext.4s v3
  v6:i64 = mul v5, 4
  v7:ptr = ptradd v0, 4
  v8:i32 = load.4u v7 align 4 tag 3
  br b3(0)
b3(v9:i64):
  v10:f32 = s2f v8
  v11:ptr = ptradd v1, v9
  v12:f32 = load.4 v11 align 4 tag 6
  v13:f32 = fmul v10, v12
  v14:ptr = ptradd v1, v9
  store.4 v14, v13 align 4 tag 6
  v15:i64 = add v9, 4
  v16:i32 = icmp.slt v15, v6
  brif v16, b4, b5
```

If the loop never ends because another thread is supposed to change the value, this option isn't the answer. Make the variable a `std::atomic`.

## When to use it

The step is on at every level from `-O1`. Turn it off to find out whether it's the reason for a problem. If your program goes wrong with optimization and works with this option, [report it](../problems.md) and say so.

Only `v++` has this option, so don't leave it in a build that also uses other compilers.

[`hoist-loop-loads`](../passes/hoist-loop-loads.md) and [`loop-carried-loads`](../passes/loop-carried-loads.md) show what happens inside the optimizer.
