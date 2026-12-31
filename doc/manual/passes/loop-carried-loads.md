# `loop-carried-loads`

`loop-carried-loads` keeps in a register what one round of a loop stores and the next one loads. The next round then doesn't have to wait for the store to finish.

## Example

```cpp
void sum(float *to, const float *a, int n) {
  for (int i = 0; i < n; i++)
    *to += a[i];
}
```

Compiled with `-O1`, the function looks like this in VIR before `loop-carried-loads` runs:

```rust hl_lines="14-15 17 25"
func @_Z3sumPfPKfi %s0 {
b0:
  v0:ptr = param 0.0
  v1:ptr = param 1.0
  v2:i64 = param 2.0
  v3:i32 = trunc v2
  v4:i64 = ext.4s v3
  v5:i64 = mul v4, 4
  v6:i32 = icmp.sgt v5, 0
  brif v6, b2, b1
b1:
  br b6
b2:
  br b3(0)
b3(v7:i64):
  v8:ptr = ptradd v1, v7
  v9:f32 = load.4 v8 align 4 tag 6
  v10:f32 = load.4 v0 align 4 tag 6
  v11:f32 = fadd v10, v9
  store.4 v0, v11 align 4 tag 6
  v12:i64 = add v7, 4
  v13:i32 = icmp.slt v12, v5
  brif v13, b4, b5
b4:
  br b3(v12)
b5:
  br b6
b6:
  ret
}
```

And after:

```rust hl_lines="14-16 25"
func @_Z3sumPfPKfi %s0 {
b0:
  v0:ptr = param 0.0
  v1:ptr = param 1.0
  v2:i64 = param 2.0
  v3:i32 = trunc v2
  v4:i64 = ext.4s v3
  v5:i64 = mul v4, 4
  v6:i32 = icmp.sgt v5, 0
  brif v6, b2, b1
b1:
  br b6
b2:
  v7:f32 = load.4 v0 align 4 tag 6
  br b3(0, v7)
b3(v8:i64, v9:f32):
  v10:ptr = ptradd v1, v8
  v11:f32 = load.4 v10 align 4 tag 6
  v12:f32 = fadd v9, v11
  store.4 v0, v12 align 4 tag 6
  v13:i64 = add v8, 4
  v14:i32 = icmp.slt v13, v5
  brif v14, b4, b5
b4:
  br b3(v13, v12)
b5:
  br b6
b6:
  ret
}
```

## Notes

The store stays in the loop, because `a` might point to the same memory.

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

To turn it off, use [`-fno-hoist-loop-loads`](../options/other-optimizations.md).

## Source

The pass is in [`src/vir/pass/loop-carried-loads.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/loop-carried-loads.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/loop-carried-loads`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/loop-carried-loads).
