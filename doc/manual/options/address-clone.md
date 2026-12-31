# Shared addresses: `-fno-address-clone`

An x86-64 instruction can add a pointer, an index, and a constant by itself. `v++` therefore gives each access the whole computation, even when several use the same address. `-fno-address-clone` computes the address once and shares it.

```cpp
struct Node { long pad[20]; long count[8]; };

long swap(Node *n, long i, long with) {
  long before = n->count[i];
  n->count[i] = with;
  return before;
}
```

This is the result of `-O2` in [VIR](../vir/index.md), the form in which `v++` optimizes:

```rust hl_lines="10 11 12"
func @_Z4swapP4Nodell %s0 {
b0:
  v0:ptr = param 0.0
  v1:i64 = param 1.0
  v2:i64 = param 2.0
  v3:i64 = mul v1, 8 nsw
  v4:ptr = ptradd v0, v3
  v5:ptr = ptradd v4, 160
  v6:i64 = load.8u v5 align 8 tag 4
  v7:i64 = mul v1, 8 nsw
  v8:ptr = ptradd v0, v7
  v9:ptr = ptradd v8, 160
  store.8 v9, v2 align 8 tag 4
  ret v6
}
```

The load and the store each have a multiplication and two additions of their own. They become part of the instruction that loads or stores, so they cost nothing extra. With `-fno-address-clone`, the address is computed once, in instructions of its own:

```rust
func @_Z4swapP4Nodell %s0 {
b0:
  v0:ptr = param 0.0
  v1:i64 = param 1.0
  v2:i64 = param 2.0
  v3:ptr = ptradd v0, 160
  v4:i64 = mul v1, 8 nsw
  v5:ptr = ptradd v3, v4
  v6:i64 = load.8u v5 align 8 tag 4
  store.8 v5, v2 align 8 tag 4
  ret v6
}
```

## When to use it

The step is on at every level from `-O1`. Turn it off to find out whether it's the reason for a problem. If your program goes wrong with optimization and works with this option, [report it](../problems.md) and say so.

Only `v++` has this option, so don't leave it in a build that also uses other compilers.

[`address-clone`](../passes/address-clone.md) and [`row-offsets`](../passes/row-offsets.md) show what happens inside the optimizer.
