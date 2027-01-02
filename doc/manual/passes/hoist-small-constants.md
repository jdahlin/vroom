# `hoist-small-constants`

`hoist-small-constants` makes a loop's small numbers once in front of it, where the processor can't have them inside the instruction that reads them. On arm64, a multiplication takes two registers, so the 33 of `h * 33` costs an instruction every round.

## Example

```cpp
unsigned hash(const char *s) {
  unsigned h = 0;
  while (*s)
    h = h * 33 + *s++;
  return h;
}
```

Compiled with `-O1` for arm64, the function looks like this in VIR before `hoist-small-constants` runs:

```rust hl_lines="12"
func @_Z4hashPKc %s0 {
b0:
  v0:ptr = param 0.0
  v1:i32 = load.1u v0
  v2:i32 = icmp.ne v1, 0
  brif v2, b2, b1
b1:
  br b6(0)
b2:
  br b3(0, v0, v1)
b3(v3:i32, v4:ptr, v5:i32):
  v6:i32 = mul v3, 33
  v7:ptr = ptradd v4, 1
  v8:i32 = add v6, v5
  v9:i32 = load.1u v7
  v10:i32 = icmp.ne v9, 0
  brif v10, b4, b5
b4:
  br b3(v8, v7, v9)
b5:
  br b6(v8)
b6(v11:i32):
  v12:i64 = ext.4u v11
  ret v12
}
```

And after:

```rust hl_lines="10 13"
func @_Z4hashPKc %s0 {
b0:
  v0:ptr = param 0.0
  v1:i32 = load.1u v0
  v2:i32 = icmp.ne v1, 0
  brif v2, b2, b1
b1:
  br b6(0)
b2:
  v3:i32 = add 33, 0
  br b3(0, v0, v1)
b3(v4:i32, v5:ptr, v6:i32):
  v7:i32 = mul v4, v3
  v8:ptr = ptradd v5, 1
  v9:i32 = add v7, v6
  v10:i32 = load.1u v8
  v11:i32 = icmp.ne v10, 0
  brif v11, b4, b5
b4:
  br b3(v9, v8, v10)
b5:
  br b6(v9)
b6(v12:i32):
  v13:i64 = ext.4u v12
  ret v13
}
```

## Notes

It takes the factor of a multiplication, a number that the loop stores, and the constant of an `and`, `or` or `xor` that doesn't fit in the instruction. A factor that's a power of two stays, because it becomes a shift.

[`hoist-loop-constants`](hoist-loop-constants.md) does the same for larger constants, and runs earlier. This pass runs late because other passes look for a small number where it's used.

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It only works for arm64.

To turn it off, use [`-fno-hoist-loop-constants`](../options/hoist-loop-constants.md), which turns off both passes.

## Source

The pass is in [`src/vir/pass/hoist-loop-constants.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/hoist-loop-constants.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/hoist-small-constants`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/hoist-small-constants).
