# `byte-loads`

`byte-loads` makes one load of a number that's put together from single bytes, with a byte swap when the bytes are in the other order. That's how portable code reads a number from a file or a network message.

## Example

```cpp
unsigned big_endian(const unsigned char *p) {
  return p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3];
}
```

Compiled with `-O2`, the function looks like this in VIR before `byte-loads` runs:

```rust hl_lines="4-16"
func @_Z10big_endianPKh %s0 {
b0:
  v0:ptr = param 0.0
  v1:i32 = load.1u v0
  v2:i32 = shl v1, 24
  v3:ptr = ptradd v0, 1
  v4:i32 = load.1u v3
  v5:i32 = shl v4, 16
  v6:i32 = or v2, v5
  v7:ptr = ptradd v0, 2
  v8:i32 = load.1u v7
  v9:i32 = shl v8, 8
  v10:i32 = or v6, v9
  v11:ptr = ptradd v0, 3
  v12:i32 = load.1u v11
  v13:i32 = or v10, v12
  v14:i64 = ext.4u v13
  ret v14
}
```

And after:

```rust hl_lines="4-5"
func @_Z10big_endianPKh %s0 {
b0:
  v0:ptr = param 0.0
  v1:i32 = load.4u v0
  v2:i32 = bswap v1
  v3:i64 = ext.4u v2
  ret v3
}
```

## Notes

With `-mstrict-align`, the pass needs to know that the address is aligned.

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-byte-loads`.

## Source

The pass is in [`src/vir/pass/byte-loads.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/byte-loads.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/byte-loads`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/byte-loads).
