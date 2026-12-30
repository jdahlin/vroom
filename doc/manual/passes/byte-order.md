# `byte-order`

`byte-order` recognizes shifts and masks that reverse a number's bytes, and uses the processor's own instruction for it.

## Example

```cpp
unsigned swap(unsigned x) {
  return x >> 24 | (x >> 8 & 0xff00) | (x << 8 & 0xff0000) | x << 24;
}
```

Compiled with `-O2`, the function looks like this in VIR before `byte-order` runs:

```rust hl_lines="5-13"
func @_Z4swapj %s0 {
b0:
  v0:i64 = param 0.0
  v1:i32 = trunc v0
  v2:i32 = lshr v1, 24
  v3:i32 = lshr v1, 8
  v4:i32 = and v3, 65280
  v5:i32 = or v2, v4
  v6:i32 = shl v1, 8
  v7:i32 = and v6, 16711680
  v8:i32 = or v5, v7
  v9:i32 = shl v1, 24
  v10:i32 = or v8, v9
  v11:i64 = ext.4u v10
  ret v11
}
```

And after:

```rust hl_lines="5"
func @_Z4swapj %s0 {
b0:
  v0:i64 = param 0.0
  v1:i32 = trunc v0
  v2:i32 = bswap v1
  v3:i64 = ext.4u v2
  ret v3
}
```

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-byte-order`.

## Source

The pass is in [`src/vir/pass/byte-order.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/byte-order.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/byte-order`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/byte-order).
