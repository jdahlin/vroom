# `join-blocks`

`join-blocks` makes one block of two when the first always goes to the second and nothing else does. Inlined calls leave chains of such blocks.

## Example

```cpp
static int twice(int x) { return x * 2; }

int f(int x) {
  return twice(x) + 1;
}
```

Compiled with `-O2`, the function looks like this in VIR before `join-blocks`, which runs here as `join-blocks-inlined`, does its work:

```rust hl_lines="6-7"
func @_Z1fi %s0 {
b0:
  v0:i64 = param 0.0
  v1:i32 = trunc v0
  v2:i32 = mul v1, 2 nsw
  br b1
b1:
  v3:i32 = add v2, 1 nsw
  v4:i64 = ext.4u v3
  ret v4
}
```

And after:

```rust
func @_Z1fi %s0 {
b0:
  v0:i64 = param 0.0
  v1:i32 = trunc v0
  v2:i32 = mul v1, 2 nsw
  v3:i32 = add v2, 1 nsw
  v4:i64 = ext.4u v3
  ret v4
}
```

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

It runs more than once, and each place in the pipeline has a name of its own: `join-blocks-inlined` and `join-blocks`. [The order of the passes](../passes.md#order) shows each of them in its place.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-join-blocks-inlined,-join-blocks`.

## Source

The pass is in [`src/vir/pass/join-blocks.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/join-blocks.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/join-blocks`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/join-blocks).
