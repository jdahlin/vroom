# `redundant-extensions`

`redundant-extensions` removes an extension or a mask when the value already fits. A `char` that's just been loaded has nothing in its upper bits to clear.

## Example

```cpp
unsigned next(unsigned char x) {
  return (x >> 4) & 0xff;
}
```

Compiled with `-O2`, the function looks like this in VIR before `redundant-extensions` runs:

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

And after:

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

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

On arm64 it runs twice, and each place in the pipeline has a name of its own: `redundant-extensions-early`, in front of [`if-conversion`](if-conversion.md), and `redundant-extensions`. [The order of the passes](../passes.md#order) shows each of them in its place.

To turn it off, use [`-fno-redundant-extensions`](../options/redundant-extensions.md).

## Source

The pass is in [`src/vir/pass/redundant-extensions.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/redundant-extensions.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/redundant-extensions`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/redundant-extensions).
