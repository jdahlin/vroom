# `hoist-loop-loads`

`hoist-loop-loads` loads a value once in front of a loop when nothing in the loop can change it.

## Example

```cpp
struct Image { int width; int scale; };

int total(const Image *image, const unsigned char *row, int n) {
  int s = 0;
  for (int i = 0; i < n; i++)
    s += row[i] * image->scale;
  return s;
}
```

Compiled with `-O1`, the function looks like this in VIR before `hoist-loop-loads`, which runs here as `hoist-loop-loads-early`, does its work:

```rust hl_lines="18-19"
func @_Z5totalPK5ImagePKhi %s0 {
b0:
  v0:ptr = param 0.0
  v1:ptr = param 1.0
  v2:i64 = param 2.0
  v3:i32 = trunc v2
  v4:i32 = icmp.sgt v3, 0
  brif v4, b1, b5
b1:
  br b2(0, 0)
b2(v5:i32, v6:i32):
  v7:i32 = icmp.slt v6, v3
  brif v7, b3, b4
b3:
  v8:i64 = ext.4s v6
  v9:ptr = ptradd v1, v8
  v10:i32 = load.1u v9
  v11:ptr = ptradd v0, 4
  v12:i32 = load.4u v11 align 4 tag 3
  v13:i32 = mul v10, v12 nsw
  v14:i32 = add v5, v13 nsw
  v15:i32 = add v6, 1 nsw
  br b2(v14, v15) finite
b4:
  br b6(v5)
b5:
  br b6(0)
b6(v16:i32):
  v17:i64 = ext.4u v16
  ret v17
}
```

And after:

```rust hl_lines="10-11"
func @_Z5totalPK5ImagePKhi %s0 {
b0:
  v0:ptr = param 0.0
  v1:ptr = param 1.0
  v2:i64 = param 2.0
  v3:i32 = trunc v2
  v4:i32 = icmp.sgt v3, 0
  brif v4, b1, b5
b1:
  v5:ptr = ptradd v0, 4
  v6:i32 = load.4u v5 align 4 tag 3
  br b2(0, 0)
b2(v7:i32, v8:i32):
  v9:i32 = icmp.slt v8, v3
  brif v9, b3, b4
b3:
  v10:i64 = ext.4s v8
  v11:ptr = ptradd v1, v10
  v12:i32 = load.1u v11
  v13:i32 = mul v12, v6 nsw
  v14:i32 = add v7, v13 nsw
  v15:i32 = add v8, 1 nsw
  br b2(v14, v15) finite
b4:
  br b6(v7)
b5:
  br b6(0)
b6(v16:i32):
  v17:i64 = ext.4u v16
  ret v17
}
```

## Notes

The load moves if every round makes it. It also moves if only some rounds do, as long as the address can always be read: a local variable, or an object that the function has by reference or as `this`.

A store in the loop that might change the value keeps the load in the loop. [`-fstrict-aliasing`](../options/strict-aliasing.md) helps to tell the two apart.

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

It runs more than once, and each place in the pipeline has a name of its own: `hoist-loop-loads-early`, `hoist-loop-loads`, and `hoist-loop-loads-rotated`. [The order of the passes](../passes.md#order) shows each of them in its place.

To turn it off, use [`-fno-hoist-loop-loads`](../options/hoist-loop-loads.md).

## Source

The pass is in [`src/vir/pass/hoist-loop-loads.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/hoist-loop-loads.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/hoist-loop-loads`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/hoist-loop-loads).
