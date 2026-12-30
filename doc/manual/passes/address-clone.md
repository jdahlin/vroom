# `address-clone`

`address-clone` gives each load and store an address computation of its own when several share a pointer plus a constant. The constant then becomes part of each instruction and takes no register.

## Example

```cpp
struct Node { long pad[20]; long count[8]; };

long swap(Node *n, long i, long with) {
  long before = n->count[i];
  n->count[i] = with;
  return before;
}
```

Compiled with `-O2`, the function looks like this in VIR before `address-clone` runs:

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

And after:

```rust hl_lines="10"
func @_Z4swapP4Nodell %s0 {
b0:
  v0:ptr = param 0.0
  v1:i64 = param 1.0
  v2:i64 = param 2.0
  v3:ptr = ptradd v0, 160
  v4:i64 = mul v1, 8 nsw
  v5:ptr = ptradd v3, v4
  v6:i64 = load.8u v5 align 8 tag 4
  v7:ptr = ptradd v3, v4
  store.8 v7, v2 align 8 tag 4
  ret v6
}
```

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for x86-64.

It runs more than once, and each place in the pipeline has a name of its own: `address-clone` and `address-clone-unrolled`. [The order of the passes](../passes.md#order) shows each of them in its place.

To turn it off, use [`-fno-address-clone`](../options/other-optimizations.md).

## Source

The pass is in [`src/vir/pass/address-clone.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/address-clone.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/address-clone`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/address-clone).
