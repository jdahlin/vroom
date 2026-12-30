# `overwritten-stores`

`overwritten-stores` drops a store when a later store in the same block replaces it, and nothing reads the memory in between.

## Example

```cpp
int state;

void set(int x) {
  state = 0;
  state = x;
}
```

Compiled with `-O2`, the function looks like this in VIR before `overwritten-stores`, which runs here as `overwritten-stores-early`, does its work:

```rust hl_lines="4"
func @_Z3seti %s0 {
b0:
  v0:i64 = param 0.0
  store.4 @state, 0:i32 align 4 tag 3
  store.4 @state, v0 align 4 tag 3
  ret
}
```

And after:

```rust
func @_Z3seti %s0 {
b0:
  v0:i64 = param 0.0
  store.4 @state, v0 align 4 tag 3
  ret
}
```

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

It runs more than once, and each place in the pipeline has a name of its own: `overwritten-stores-early` and `overwritten-stores`. [The order of the passes](../passes.md#order) shows each of them in its place.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-overwritten-stores-early,-overwritten-stores`.

## Source

The pass is in [`src/vir/pass/overwritten-stores.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/overwritten-stores.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/overwritten-stores`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/overwritten-stores).
