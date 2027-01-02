# `unroll`

`unroll` writes out every round of a short loop that runs a fixed number of times. The counter becomes a constant in each copy, so the test, the branch, and the address computation go away.

## Example

```cpp
int sum(const int *p) {
  int s = 0;
  for (int i = 0; i < 4; i++)
    s += p[i];
  return s;
}
```

Compiled with `-O2`, the function looks like this in VIR before `unroll` runs:

```rust hl_lines="4-6 9-10 21-22 26"
func @_Z3sumPKi %s0 {
b0:
  v0:ptr = param 0.0
  br b1(0, 0)
b1(v1:i32, v2:i32):
  v3:i64 = ext.4s v2
  v4:i32 = trunc v3
  v5:i32 = icmp.slt v4, 4
  brif v5, b2, b4
b2:
  v6:i64 = ext.4s v2
  v7:i32 = trunc v6
  v8:i64 = ext.4s v7
  v9:i64 = mul v8, 4 nsw
  v10:ptr = ptradd v0, v9
  v11:i64 = load.4s v10 align 4 tag 3
  v12:i32 = trunc v11
  v13:i64 = ext.4s v1
  v14:i32 = trunc v13
  v15:i32 = add v14, v12 nsw
  br b3
b3:
  v16:i64 = ext.4s v2
  v17:i32 = trunc v16
  v18:i32 = add v17, 1 nsw
  br b1(v15, v18) finite
b4:
  v19:i64 = ext.4s v1
  v20:i32 = trunc v19
  v21:i64 = ext.4u v20
  ret v21
}
```

And after:

```rust hl_lines="4 7-8 10-23 33-45 48-50"
func @_Z3sumPKi %s0 {
b0:
  v0:ptr = param 0.0
  v1:i64 = ext.4s 0:i32
  v2:i32 = trunc v1
  v3:i32 = icmp.slt v2, 4
  v4:i64 = ext.4s 0:i32
  v5:i32 = trunc v4
  v6:i64 = ext.4s v5
  v7:i64 = mul v6, 4 nsw
  v8:ptr = ptradd v0, v7
  v9:i64 = load.4s v8 align 4 tag 3
  v10:i32 = trunc v9
  v11:i64 = ext.4s 0:i32
  v12:i32 = trunc v11
  v13:i32 = add v12, v10 nsw
  v14:i64 = ext.4s 0:i32
  v15:i32 = trunc v14
  v16:i32 = add v15, 1 nsw
  v17:i64 = ext.4s 1:i32
  v18:i32 = trunc v17
  v19:i32 = icmp.slt v18, 4
  v20:i64 = ext.4s 1:i32
  v21:i32 = trunc v20
  v22:i64 = ext.4s v21
  v23:i64 = mul v22, 4 nsw
  v24:ptr = ptradd v0, v23
  v25:i64 = load.4s v24 align 4 tag 3
  v26:i32 = trunc v25
  v27:i64 = ext.4s v13
  v28:i32 = trunc v27
  v29:i32 = add v28, v26 nsw
  v30:i64 = ext.4s 1:i32
  v31:i32 = trunc v30
  v32:i32 = add v31, 1 nsw
  v33:i64 = ext.4s 2:i32
  v34:i32 = trunc v33
  v35:i32 = icmp.slt v34, 4
  v36:i64 = ext.4s 2:i32
  v37:i32 = trunc v36
  v38:i64 = ext.4s v37
  v39:i64 = mul v38, 4 nsw
  v40:ptr = ptradd v0, v39
  v41:i64 = load.4s v40 align 4 tag 3
  v42:i32 = trunc v41
  v43:i64 = ext.4s v29
  v44:i32 = trunc v43
  v45:i32 = add v44, v42 nsw
  v46:i64 = ext.4s 2:i32
  v47:i32 = trunc v46
  ; ... 27 more lines
```

## Notes

The loop may have at most 16 rounds and 640 instructions in all, or 8 rounds when [`vectorize`](vectorize.md) may want it. After `vectorize`, a loop on vectors that runs only once is written out too. Its body can't branch or call; [`unroll-branches`](unroll-branches.md) takes those.

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

It runs more than once, and each place in the pipeline has a name of its own: `unroll`, `unroll-converted`, and `unroll-folded`. [The order of the passes](../passes.md#order) shows each of them in its place.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-unroll,-unroll-converted,-unroll-folded`.

## Source

The pass is in [`src/vir/pass/unroll.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/unroll.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/unroll`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/unroll).
