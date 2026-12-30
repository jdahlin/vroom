# `unroll-branches`

`unroll-branches` writes out every round of a short loop that branches or calls inside.

## Example

```c
unsigned leb(const unsigned char *p) {
  unsigned result = 0, shift = 0;
  do {
    unsigned char byte = *p++;
    result |= (byte & 0x7f) << shift;
    shift += 7;
    if (!(byte & 0x80))
      break;
  } while (shift < 14);
  return result;
}
```

Compiled as C with `-O2`, the function looks like this in VIR before `unroll-branches` runs:

```rust hl_lines="4-5 11-13 21"
func @leb %s0 {
b0:
  v0:ptr = param 0.0
  br b1(v0, 0, 0)
b1(v1:ptr, v2:i32, v3:i32):
  v4:ptr = ptradd v1, 1
  v5:i32 = load.1u v1
  v6:i32 = ext.1u v5
  v7:i32 = ext.1u v6
  v8:i32 = and v7, 127
  v9:i32 = shl v8, v3
  v10:i32 = or v2, v9
  v11:i32 = add v3, 7
  v12:i32 = ext.1u v6
  v13:i32 = and v12, 128
  brif v13, b2, b4
b2:
  v14:i32 = icmp.uge v11, 14
  brif v14, b4, b3
b3:
  br b1(v4, v10, v11) finite
b4:
  v15:i64 = ext.4u v10
  br b5
b5:
  ret v15
}
```

And after:

```rust hl_lines="2 5-6 12-15 21-35 38-39 41"
func @leb %s0 {
  slot $0 size 4 align 4
b0:
  v0:ptr = param 0.0
  br b1
b1:
  v1:ptr = ptradd v0, 1
  v2:i32 = load.1u v0
  v3:i32 = ext.1u v2
  v4:i32 = ext.1u v3
  v5:i32 = and v4, 127
  v6:i32 = shl v5, 0
  v7:i32 = or 0, v6
  store.4 $0, v7 align 4
  v8:i32 = add 0, 7
  v9:i32 = ext.1u v3
  v10:i32 = and v9, 128
  brif v10, b2, b6
b2:
  v11:i32 = icmp.uge v8, 14
  br b3
b3:
  br b4 finite
b4:
  v12:ptr = ptradd v1, 1
  v13:i32 = load.1u v1
  v14:i32 = ext.1u v13
  v15:i32 = ext.1u v14
  v16:i32 = and v15, 127
  v17:i32 = shl v16, 7
  v18:i32 = or v7, v17
  store.4 $0, v18 align 4
  v19:i32 = add 7, 7
  v20:i32 = ext.1u v14
  v21:i32 = and v20, 128
  brif v21, b5, b6
b5:
  v22:i32 = icmp.uge v19, 14
  br b6
b6:
  v23:i32 = load.4u $0 align 4
  v24:i64 = ext.4u v23
  br b7
b7:
  ret v24
}
```

## Notes

The limits are 8 rounds and 480 instructions.

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

It runs more than once, and each place in the pipeline has a name of its own: `unroll-branches` and `unroll-branches-again`. [The order of the passes](../passes.md#order) shows each of them in its place.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-unroll-branches,-unroll-branches-again`.

## Source

The pass is in [`src/vir/pass/unroll-branches.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/unroll-branches.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/unroll-branches`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/unroll-branches).
