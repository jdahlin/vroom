# `vectorize-rest`

`vectorize-rest` handles the bytes that a vector loop leaves over four at a time, instead of one at a time.

## Example

```cpp
void clear(char *flags, long from, long to, long step) {
  for (long k = from; k <= to; k += step)
    flags[k] = 0;
}
```

Compiled with `-O2`, the function looks like this in VIR before `vectorize-rest` runs:

```rust
func @_Z5clearPclll %s0 {
b0:
  v0:ptr = param 0.0
  v1:i64 = param 1.0
  v2:i64 = param 2.0
  v3:i64 = param 3.0
  br b1
b1:
  v4:i32 = icmp.sle v1, v2
  v5:i32 = icmp.eq v3, 1
  v6:i32 = and v4, v5
  v7:i64 = sub v2, v1
  v8:i64 = add v7, 1
  v9:i32 = icmp.sge v8, 16
  v10:i32 = and v9, v6
  brif v10, b3, b2
b2:
  br b7(v1)
b3:
  v11:i64 = and v8, -16
  v12:i16x8 = vsplat 0
  v13:ptr = ptradd v0, v1
  br b4(v11, v1, 0)
b4(v14:i64, v15:i64, v16:i64):
  v17:ptr = ptradd v13, v16
  v18:f64 = vnarrow v12
  store.8 v17, v18
  v19:i64 = add v16, 8
  v20:ptr = ptradd v13, v19
  v21:f64 = vnarrow v12
  store.8 v20, v21
  v22:i64 = add v16, 16
  v23:i32 = icmp.ne v22, v11
  brif v23, b5, b6
b5:
  br b4(v14, v15, v22)
b6:
  v24:i64 = add v1, v11
  br b7(v24)
b7(v25:i64):
  br b8(v25)
b8(v26:i64) short:
  v27:i32 = icmp.sle v26, v2
  brif v27, b9, b10
b9:
  v28:ptr = ptradd v0, v26
  store.1 v28, 0:i32
  v29:i64 = add v26, v3 nsw
  br b8(v29) finite
b10:
  ret
}
```

And after:

```rust hl_lines="41-50"
func @_Z5clearPclll %s0 {
b0:
  v0:ptr = param 0.0
  v1:i64 = param 1.0
  v2:i64 = param 2.0
  v3:i64 = param 3.0
  br b1
b1:
  v4:i32 = icmp.sle v1, v2
  v5:i32 = icmp.eq v3, 1
  v6:i32 = and v4, v5
  v7:i64 = sub v2, v1
  v8:i64 = add v7, 1
  v9:i32 = icmp.sge v8, 16
  v10:i32 = and v9, v6
  brif v10, b3, b2
b2:
  br b7(v1)
b3:
  v11:i64 = and v8, -16
  v12:i16x8 = vsplat 0
  v13:ptr = ptradd v0, v1
  br b4(v11, v1, 0)
b4(v14:i64, v15:i64, v16:i64):
  v17:ptr = ptradd v13, v16
  v18:f64 = vnarrow v12
  store.8 v17, v18
  v19:i64 = add v16, 8
  v20:ptr = ptradd v13, v19
  v21:f64 = vnarrow v12
  store.8 v20, v21
  v22:i64 = add v16, 16
  v23:i32 = icmp.ne v22, v11
  brif v23, b5, b6
b5:
  br b4(v14, v15, v22)
b6:
  v24:i64 = add v1, v11
  br b7(v24)
b7(v25:i64):
  br b8
b8:
  v26:i32 = icmp.sle v25, v2
  v27:i32 = icmp.eq v3, 1
  v28:i32 = and v26, v27
  v29:i64 = sub v2, v25
  v30:i64 = add v29, 1
  v31:i32 = icmp.sge v30, 4
  v32:i32 = and v31, v28
  brif v32, b10, b9
  ; ... 33 more lines
```

## When it runs

It runs at `-O2`, `-O3`, `-Ofast` and `-Os`, but not at `-Oz`. It works for every architecture.

To turn it off, use [`-fno-vectorize`](../options/vectorize.md).

## Source

The pass is in [`src/vir/pass/vectorize.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/vectorize.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/vectorize-rest`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/vectorize-rest).
