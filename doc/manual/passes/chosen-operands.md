# `chosen-operands`

`chosen-operands` looks for a sum that goes on with a term or without it, and adds the term or 0 instead.

## Example

```cpp
unsigned bits(const unsigned char *v) {
  unsigned set = 0;
  for (int i = 0; i < 3; i++)
    if (v[i])
      set |= 1u << v[i];
  return set;
}
```

Compiled with `-O2` for arm64, the function looks like this in VIR before `chosen-operands` runs:

```rust hl_lines="7 11 13 18 19"
func @_Z4bitsPKh %s0 {
b0:
  v0:ptr = param 0.0
  v1:i32 = load.1u v0
  v2:i32 = shl 1, v1
  v3:i32 = icmp.ne v1, 0
  v4:i32 = select v3, v2, 0
  v5:ptr = ptradd v0, 1
  v6:i32 = load.1u v5
  v7:i32 = shl 1, v6
  v8:i32 = or v4, v7
  v9:i32 = icmp.ne v6, 0
  v10:i32 = select v9, v8, v4
  v11:ptr = ptradd v0, 2
  v12:i32 = load.1u v11
  v13:i32 = shl 1, v12
  v14:i32 = icmp.ne v12, 0
  v15:i32 = select v14, v13, 0
  v16:i32 = or v10, v15
  v17:i64 = ext.4u v16
  ret v17
}
```

And after:

```rust hl_lines="7 12 13 18 19"
func @_Z4bitsPKh %s0 {
b0:
  v0:ptr = param 0.0
  v1:i32 = load.1u v0
  v2:i32 = shl 1, v1
  v3:i32 = icmp.ne v1, 0
  v4:i32 = select v3, v2, 0
  v5:ptr = ptradd v0, 1
  v6:i32 = load.1u v5
  v7:i32 = shl 1, v6
  v8:i32 = icmp.ne v6, 0
  v9:i32 = select v8, v7, 0
  v10:i32 = or v4, v9
  v11:ptr = ptradd v0, 2
  v12:i32 = load.1u v11
  v13:i32 = shl 1, v12
  v14:i32 = icmp.ne v12, 0
  v15:i32 = select v14, v13, 0
  v16:i32 = or v10, v15
  v17:i64 = ext.4u v16
  ret v17
}
```

There are as many instructions as before. But each round used to wait for two instructions of the round before, the `or` and the `select`. Now it waits for the `or` alone.

## Notes

It works for `+`, `-`, `|` and `^` of integers. Some terms cost nothing extra, because the processor's addition takes them along: a product, a shift by a constant, or a small number. The pass leaves those alone.

In a loop that isn't unrolled, [`if-conversion`](if-conversion.md) does the same.

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works only for arm64.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-chosen-operands`.

## Source

The pass is in [`src/vir/pass/chosen-operands.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/chosen-operands.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/chosen-operands`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/chosen-operands).
