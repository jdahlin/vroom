# `carry-chains`

`carry-chains` adds numbers of more than one word with `adc`, which takes the carry from the word before straight from the processor's flags. Subtraction uses `sbb`, which arm64 calls `sbc`.

## Example

```cpp
unsigned __int128 add(unsigned __int128 a, unsigned __int128 b) {
  return a + b;
}
```

Compiled with `-O2`, the function looks like this in VIR before `carry-chains` runs:

```rust hl_lines="8-11"
func @_Z3addoo %s0 {
b0:
  v0:i64 = param 0.0
  v1:i64 = param 0.1
  v2:i64 = param 1.0
  v3:i64 = param 1.1
  v4:i64 = add v0, v2
  v5:i32 = icmp.ult v4, v0
  v6:i64 = add v1, v3
  v7:i64 = ext.4u v5
  v8:i64 = add v6, v7
  ret v4, v8
}
```

And after:

```rust hl_lines="8-9"
func @_Z3addoo %s0 {
b0:
  v0:i64 = param 0.0
  v1:i64 = param 0.1
  v2:i64 = param 1.0
  v3:i64 = param 1.1
  v4:i64 = add v0, v2
  v5:i32 = carry v4
  v6:i64 = addc v1, v3, v5
  ret v4, v6
}
```

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for x86-64 and arm64.

To turn it off, use [`-fno-carry-flags`](../options/carry-flags.md).

## Source

The pass is in [`src/vir/pass/carry-chains.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/carry-chains.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/carry-chains`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/carry-chains).
