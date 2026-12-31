# Addition in `p++` done early: `-fno-sink-increments`

In `*p++`, the old value of `p` is used and the new one is kept. `v++` does the addition after the last use of the old value, so that both fit in one register. `-fno-sink-increments` does the addition first.

```cpp
void copy(char *to, const char *from) {
  do {
    *to++ = *from;
  } while (*from++);
}
```

This is the result of `-O2` in [VIR](../vir/index.md), the form in which `v++` optimizes:

```rust hl_lines="9 12"
func @_Z4copyPcPKc %s0 {
b0:
  v0:ptr = param 0.0
  v1:ptr = param 1.0
  br b1(v0, v1)
b1(v2:ptr, v3:ptr):
  v4:i32 = load.1s v3
  store.1 v2, v4
  v5:ptr = ptradd v2, 1
  v6:i32 = load.1s v3
  v7:i32 = icmp.ne v6, 0
  v8:ptr = ptradd v3, 1
  brif v7, b2, b3
b2:
  br b1(v5, v8)
b3:
  ret
}
```

With `-fno-sink-increments`, each addition comes before the last use of the old pointer. The old and the new one then need registers of their own, and are copied at the end of each round:

```rust hl_lines="8 10"
func @_Z4copyPcPKc %s0 {
b0:
  v0:ptr = param 0.0
  v1:ptr = param 1.0
  br b1(v0, v1)
b1(v2:ptr, v3:ptr):
  v4:i32 = load.1s v3
  v5:ptr = ptradd v2, 1
  store.1 v2, v4
  v6:ptr = ptradd v3, 1
  v7:i32 = load.1s v3
  v8:i32 = icmp.ne v7, 0
  brif v8, b2, b3
b2:
  br b1(v5, v6)
b3:
  ret
}
```

## When to use it

The step is on at every level from `-O1`. Turn it off to find out whether it's the reason for a problem. If your program goes wrong with optimization and works with this option, [report it](../problems.md) and say so.

Only `v++` has this option, so don't leave it in a build that also uses other compilers.

[`increment-sink`](../passes/increment-sink.md) shows what happens inside the optimizer.
