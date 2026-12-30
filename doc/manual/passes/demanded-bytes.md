# `demanded-bytes`

`demanded-bytes` drops an extension or a mask when nobody reads the bytes that it changes. C computes `char` and `short` as `int`, which leaves many of them.

## Example

```cpp
unsigned char add(unsigned char a, unsigned char b, unsigned char c) {
  unsigned char s = a + b;
  return s + c;
}
```

Compiled with `-O2`, the function looks like this in VIR before `demanded-bytes`, which runs here as `demanded-bytes-summed`, does its work:

```rust hl_lines="7 9 11-15"
func @_Z3addhhh %s0 {
b0:
  v0:i64 = param 0.0 byte
  v1:i64 = param 1.0 byte
  v2:i64 = param 2.0 byte
  v3:i32 = trunc v0
  v4:i32 = ext.1u v3
  v5:i32 = trunc v1
  v6:i32 = ext.1u v5
  v7:i32 = trunc v2
  v8:i32 = ext.1u v7
  v9:i32 = add v4, v6 nsw
  v10:i32 = ext.1u v9
  v11:i32 = add v10, v8 nsw
  v12:i32 = ext.1u v11
  v13:i64 = ext.4u v12
  ret v13 byte
}
```

And after:

```rust hl_lines="9-10"
func @_Z3addhhh %s0 {
b0:
  v0:i64 = param 0.0 byte
  v1:i64 = param 1.0 byte
  v2:i64 = param 2.0 byte
  v3:i32 = trunc v0
  v4:i32 = trunc v1
  v5:i32 = trunc v2
  v6:i32 = add v3, v4
  v7:i32 = add v6, v5
  v8:i64 = ext.4u v7
  ret v8 byte
}
```

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

It runs more than once, and each place in the pipeline has a name of its own: `demanded-bytes-summed` and `demanded-bytes`. [The order of the passes](../passes.md#order) shows each of them in its place.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-demanded-bytes-summed,-demanded-bytes`.

## Source

The pass is in [`src/vir/pass/demanded-bytes.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/demanded-bytes.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/demanded-bytes`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/demanded-bytes).
