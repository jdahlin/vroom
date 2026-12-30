# `pointer-inductions`

`pointer-inductions` counts with one counter in a loop that moves several pointers along. The pointers are then the start plus an offset, and need no registers of their own.

## Example

```cpp
void add(float *a, const float *b, const float *c, int n) {
  for (int i = 0; i < n; i++)
    *a++ = *b++ + *c++;
}
```

Compiled with `-O1`, the function looks like this in VIR before `pointer-inductions` runs:

```rust
func @_Z3addPfPKfS1_i %s0 {
b0:
  v0:ptr = param 0.0
  v1:ptr = param 1.0
  v2:ptr = param 2.0
  v3:i64 = param 3.0
  v4:i32 = trunc v3
  br b1(v0, v1, v2, 0)
b1(v5:ptr, v6:ptr, v7:ptr, v8:i32):
  v9:i32 = icmp.slt v8, v4
  brif v9, b2, b3
b2:
  v10:ptr = ptradd v6, 4
  v11:f32 = load.4 v6 align 4 tag 6
  v12:ptr = ptradd v7, 4
  v13:f32 = load.4 v7 align 4 tag 6
  v14:f32 = fadd v11, v13
  v15:ptr = ptradd v5, 4
  store.4 v5, v14 align 4 tag 6
  v16:i32 = add v8, 1 nsw
  br b1(v15, v10, v12, v16) finite
b3:
  ret
}
```

And after:

```rust hl_lines="13-15 18-19 23-24"
func @_Z3addPfPKfS1_i %s0 {
b0:
  v0:ptr = param 0.0
  v1:ptr = param 1.0
  v2:ptr = param 2.0
  v3:i64 = param 3.0
  v4:i32 = trunc v3
  br b1(v0, v1, v2, 0)
b1(v5:ptr, v6:ptr, v7:ptr, v8:i32):
  v9:i32 = icmp.slt v8, v4
  brif v9, b2, b3
b2:
  v10:i64 = ext.4s v8
  v11:i64 = mul v10, 4
  v12:ptr = ptradd v1, v11
  v13:ptr = ptradd v12, 4
  v14:f32 = load.4 v12 align 4 tag 6
  v15:i64 = mul v10, 4
  v16:ptr = ptradd v2, v15
  v17:ptr = ptradd v16, 4
  v18:f32 = load.4 v16 align 4 tag 6
  v19:f32 = fadd v14, v18
  v20:i64 = mul v10, 4
  v21:ptr = ptradd v0, v20
  v22:ptr = ptradd v21, 4
  store.4 v21, v19 align 4 tag 6
  v23:i32 = add v8, 1 nsw
  br b1(v22, v13, v17, v23) finite
b3:
  ret
}
```

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-pointer-inductions`.

## Source

The pass is in [`src/vir/pass/pointer-inductions.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/pointer-inductions.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp).
