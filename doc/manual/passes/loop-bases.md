# `loop-bases`

`loop-bases` adds the part of an index that a loop doesn't change to the address in front of the loop. What's left of the index is the counter.

## Example

```cpp
float blur(const float *w, const float *c, int pad, int n) {
  float sum = 0;
  for (int i = 0; i < n; ++i)
    sum += w[pad + i] * c[i];
  return sum;
}
```

Compiled with `-O1`, the function looks like this in VIR before `loop-bases` runs:

```rust hl_lines="14 16"
func @_Z4blurPKfS0_ii %s0 {
b0:
  v0:ptr = param 0.0
  v1:ptr = param 1.0
  v2:i64 = param 2.0
  v3:i64 = param 3.0
  v4:i32 = trunc v2
  v5:i32 = trunc v3
  br b1(0x0p+0, 0)
b1(v6:f32, v7:i32):
  v8:i32 = icmp.slt v7, v5
  brif v8, b2, b3
b2:
  v9:i32 = add v4, v7 nsw
  v10:i64 = ext.4s v9
  v11:i64 = mul v10, 4 nsw
  v12:ptr = ptradd v0, v11
  v13:f32 = load.4 v12 align 4 tag 6
  v14:i64 = ext.4s v7
  v15:i64 = mul v14, 4 nsw
  v16:ptr = ptradd v1, v15
  v17:f32 = load.4 v16 align 4 tag 6
  v18:f32 = fmul v13, v17
  v19:f32 = fadd v6, v18
  v20:i32 = add v7, 1 nsw
  br b1(v19, v20) finite
b3:
  ret v6
}
```

And after:

```rust hl_lines="9-11 18"
func @_Z4blurPKfS0_ii %s0 {
b0:
  v0:ptr = param 0.0
  v1:ptr = param 1.0
  v2:i64 = param 2.0
  v3:i64 = param 3.0
  v4:i32 = trunc v2
  v5:i32 = trunc v3
  v6:i64 = ext.4s v4
  v7:i64 = mul v6, 4
  v8:ptr = ptradd v0, v7
  br b1(0x0p+0, 0)
b1(v9:f32, v10:i32):
  v11:i32 = icmp.slt v10, v5
  brif v11, b2, b3
b2:
  v12:i64 = ext.4s v10
  v13:i64 = mul v12, 4
  v14:ptr = ptradd v8, v13
  v15:f32 = load.4 v14 align 4 tag 6
  v16:i64 = ext.4s v10
  v17:i64 = mul v16, 4 nsw
  v18:ptr = ptradd v1, v17
  v19:f32 = load.4 v18 align 4 tag 6
  v20:f32 = fmul v15, v19
  v21:f32 = fadd v9, v20
  v22:i32 = add v10, 1 nsw
  br b1(v21, v22) finite
b3:
  ret v9
}
```

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-loop-bases`.

## Source

The pass is in [`src/vir/pass/loop-bases.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/loop-bases.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/loop-bases`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/loop-bases).
