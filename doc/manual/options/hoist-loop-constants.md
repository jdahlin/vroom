# Constants loaded in the loop: `-fno-hoist-loop-constants`

`v++` loads the constants that a loop needs once, before the loop. `-fno-hoist-loop-constants` loads them where they're used.

```cpp
void grow(double *v, int n) {
  for (int i = 0; i < n; i++)
    v[i] = v[i] * 3.7;
}
```

This is the loop at `-O1`, with the lines just before it. It's written in [VIR](../vir/index.md), the form in which `v++` optimizes:

```rust hl_lines="2 7"
b2:
  v6:f64 = bitcast 4615514078110652826
  br b3(0)
b3(v7:i64):
  v8:ptr = ptradd v0, v7
  v9:f64 = load.8 v8 align 8 tag 7
  v10:f64 = fmul v6, v9
  v11:ptr = ptradd v0, v7
  store.8 v11, v10 align 8 tag 7
  v12:i64 = add v7, 8
  v13:i32 = icmp.slt v12, v4
  brif v13, b4, b5
```

The large number in `b2` is 3.7, bit for bit. With `-fno-hoist-loop-constants`, 3.7 is part of the multiplication, written in hexadecimal. The processor then reads it from memory in every round:

```rust hl_lines="6"
b2:
  br b3(0)
b3(v6:i64):
  v7:ptr = ptradd v0, v6
  v8:f64 = load.8 v7 align 8 tag 7
  v9:f64 = fmul v8, 0x1.d99999999999ap+1
  v10:ptr = ptradd v0, v6
  store.8 v10, v9 align 8 tag 7
  v11:i64 = add v6, 8
  v12:i32 = icmp.slt v11, v4
  brif v12, b4, b5
```

## When to use it

The step is on at every level from `-O1`. Turn it off to find out whether it's the reason for a problem. If your program goes wrong with optimization and works with this option, [report it](../problems.md) and say so.

Only `v++` has this option, so don't leave it in a build that also uses other compilers.

[`hoist-loop-constants`](../passes/hoist-loop-constants.md) shows what happens inside the optimizer. On arm64, the option also turns off [`hoist-small-constants`](../passes/hoist-small-constants.md).
