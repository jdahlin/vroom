# `integer-addresses`

`integer-addresses` turns an address that was computed as an integer back into a pointer plus an offset. The offset can then be part of the load or store. Tagged pointers, as in V8, are such addresses.

## Example

```cpp
int field(unsigned long tagged) {
  return *(int *)(tagged - 1 + 48);
}
```

Compiled with `-O2`, the function looks like this in VIR before `integer-addresses` runs:

```rust hl_lines="4-6"
func @_Z5fieldm %s0 {
b0:
  v0:i64 = param 0.0
  v1:i64 = sub v0, 1
  v2:i64 = add v1, 48
  v3:ptr = i2p v2
  v4:i64 = load.4s v3 align 4 tag 3
  v5:i32 = trunc v4
  v6:i64 = ext.4u v5
  ret v6
}
```

And after:

```rust hl_lines="4-5"
func @_Z5fieldm %s0 {
b0:
  v0:i64 = param 0.0
  v1:ptr = i2p v0 exposed
  v2:ptr = ptradd v1, 47
  v3:i64 = load.4s v2 align 4 tag 3
  v4:i32 = trunc v3
  v5:i64 = ext.4u v4
  ret v5
}
```

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for x86-64 and arm64.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-integer-addresses`.

## Source

The pass is in [`src/vir/pass/integer-addresses.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/integer-addresses.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/integer-addresses`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/integer-addresses).
