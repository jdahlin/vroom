# Conversions that change nothing: `-fno-redundant-extensions`

Converting a small number to a larger type clears or copies the upper bits. `v++` leaves that out when it knows that they're right already. `-fno-redundant-extensions` always does the conversion.

```cpp
unsigned next(unsigned char x) {
  return (x >> 4) & 0xff;
}
```

This is the result of `-O2` in [VIR](../vir/index.md), the form in which `v++` optimizes:

```rust
func @_Z4nexth %s0 {
b0:
  v0:i64 = param 0.0 byte
  v1:i32 = trunc v0
  v2:i32 = ashr v1, 4
  v3:i64 = ext.4u v2
  ret v3
}
```

With `-fno-redundant-extensions`, `x` is extended first, and the mask at the end is there too:

```rust hl_lines="5 7"
func @_Z4nexth %s0 {
b0:
  v0:i64 = param 0.0 byte
  v1:i32 = trunc v0
  v2:i32 = ext.1u v1
  v3:i32 = ashr v2, 4
  v4:i32 = and v3, 255
  v5:i64 = ext.4u v4
  ret v5
}
```

The function that calls `next` has already extended `x`.

## When to use it

The step is on at every level from `-O1`. Turn it off to find out whether it's the reason for a problem. If your program goes wrong with optimization and works with this option, [report it](../problems.md) and say so.

Only `v++` has this option, so don't leave it in a build that also uses other compilers.

[`redundant-extensions`](../passes/redundant-extensions.md) shows what happens inside the optimizer.
