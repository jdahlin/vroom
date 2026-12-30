# `x86-population`

`x86-population` writes out a count of one bits for a processor without the `popcnt` instruction. The count becomes sums of ever wider bit fields and one multiplication.

## Example

```cpp
int bits(unsigned long x) {
  return __builtin_popcountl(x);
}
```

Compiled with `-O2`, the function looks like this in VIR before `x86-population` runs:

```rust hl_lines="4"
func @_Z4bitsm %s0 {
b0:
  v0:i64 = param 0.0
  v1:i64 = popcnt v0
  v2:i32 = trunc v1
  v3:i64 = ext.4u v2
  ret v3
}
```

And after:

```rust hl_lines="4-15"
func @_Z4bitsm %s0 {
b0:
  v0:i64 = param 0.0
  v1:i64 = lshr v0, 1
  v2:i64 = and v1, 6148914691236517205
  v3:i64 = sub v0, v2
  v4:i64 = lshr v3, 2
  v5:i64 = and v4, 3689348814741910323
  v6:i64 = and v3, 3689348814741910323
  v7:i64 = add v6, v5
  v8:i64 = lshr v7, 4
  v9:i64 = add v7, v8
  v10:i64 = and v9, 1085102592571150095
  v11:i64 = mul v10, 72340172838076673
  v12:i64 = lshr v11, 56
  v13:i32 = trunc v12
  v14:i64 = ext.4u v13
  ret v14
}
```

## Notes

With `-mpopcnt`, or a `-march=` whose processor has the instruction, the pass leaves the count alone.

## When it runs

It runs at every level. It works for x86-64.

You can't turn it off, because the code generator relies on it.

## Source

The pass is in [`src/arch/x64/vir/population.cpp`](https://github.com/jdahlin/vroom/blob/main/src/arch/x64/vir/population.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp).
