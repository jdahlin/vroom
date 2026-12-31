# `row-offsets`

`row-offsets` moves the constant in an address behind the index, where x86-64 can make it part of the instruction. An array inside a struct has such an address.

## Example

```cpp
unsigned entry(const unsigned (*table)[256], unsigned long w) {
  return table[3][w >> 8 & 0xff];
}
```

Compiled with `-O2`, the function looks like this in VIR before `row-offsets` runs:

```rust hl_lines="5"
func @_Z5entryPA256_Kjm %s0 {
b0:
  v0:ptr = param 0.0
  v1:i64 = param 1.0
  v2:ptr = ptradd v0, 3072
  v3:i64 = lshr v1, 8
  v4:i64 = and v3, 255
  v5:i64 = mul v4, 4 nsw
  v6:ptr = ptradd v2, v5
  v7:i64 = load.4u v6 align 4 tag 3
  ret v7
}
```

And after:

```rust hl_lines="9"
func @_Z5entryPA256_Kjm %s0 {
b0:
  v0:ptr = param 0.0
  v1:i64 = param 1.0
  v2:i64 = lshr v1, 8
  v3:i64 = and v2, 255
  v4:i64 = mul v3, 4 nsw
  v5:ptr = ptradd v0, v4
  v6:ptr = ptradd v5, 3072
  v7:i64 = load.4u v6 align 4 tag 3
  ret v7
}
```

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for x86-64.

To turn it off, use [`-fno-address-clone`](../options/other-optimizations.md).

## Source

The pass is in [`src/vir/pass/row-offsets.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/row-offsets.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/row-offsets`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/row-offsets).
