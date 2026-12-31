# Carry computed by comparing: `-fno-carry-flags`

When an addition overflows, the processor remembers that in a flag. `v++` uses the flag for numbers of 128 bits, and when your code checks for overflow. `-fno-carry-flags` finds out by comparing the result instead.

```cpp
unsigned __int128 add(unsigned __int128 a, unsigned __int128 b) {
  return a + b;
}
```

This is the result of `-O2` in [VIR](../vir/index.md), the form in which `v++` optimizes:

```rust hl_lines="8 9"
func @_Z3addoo %s0 {
b0:
  v0:i64 = param 0.0
  v1:i64 = param 0.1
  v2:i64 = param 1.0
  v3:i64 = param 1.1
  v4:i64 = add v0, v2
  v5:i32 = carry v4
  v6:i64 = addc v1, v3, v5
  ret v4, v6
}
```

With `-fno-carry-flags`, a comparison finds the carry, and one more addition adds it:

```rust hl_lines="8 9 10 11"
func @_Z3addoo %s0 {
b0:
  v0:i64 = param 0.0
  v1:i64 = param 0.1
  v2:i64 = param 1.0
  v3:i64 = param 1.1
  v4:i64 = add v0, v2
  v5:i64 = add v1, v3
  v6:i32 = icmp.ult v4, v0
  v7:i64 = ext.4u v6
  v8:i64 = add v5, v7
  ret v4, v8
}
```

## When to use it

The step is on at every level from `-O1`. Turn it off to find out whether it's the reason for a problem. If your program goes wrong with optimization and works with this option, [report it](../problems.md) and say so.

Only `v++` has this option, so don't leave it in a build that also uses other compilers.

[`carry-chains`](../passes/carry-chains.md) and [`carry-placement`](../passes/carry-placement.md) show what happens inside the optimizer.
