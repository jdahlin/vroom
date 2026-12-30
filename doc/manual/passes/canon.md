# `canon`

`canon` puts a function in canonical form: the blocks in the order that control reaches them, the values numbered in that order, and no block that nothing jumps to. Every other pass relies on this form, so `canon` runs first, at every level.

## Example

```cpp
int f(int x) {
  return x + 1;
  x = 2;
  return x;
}
```

With `-O2`, the function starts out as this VIR:

```rust
func @_Z1fi %s0 {
  slot $0 size 4 align 4
b0:
  v0:i64 = param 0.0
  v1:i32 = trunc v0
  store.4 $0, v1 align 4
  v2:i64 = load.4s $0 align 4 tag 3
  v3:i32 = trunc v2
  v4:i32 = add v3, 1 nsw
  v5:i64 = ext.4u v4
  ret v5
}
```

## Notes

VIR is printed from `canon` on, so this is its output. The code after the first `return` is already gone.

## When it runs

It runs at every level. It works for every architecture.

You can't turn it off, because the code generator relies on it.

## Source

The pass is in [`src/vir/vir.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/vir.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp).
