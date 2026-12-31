# `strided-indexes`

`strided-indexes` gives `i * stride` a counter of its own that grows by `stride` each round. An addition replaces a multiplication.

## Example

```cpp
double column(const double *p, long stride, long n) {
  double s = 0;
  for (long i = 0; i < n; i++)
    s += p[i * stride];
  return s;
}
```

Compiled with `-O1`, the function looks like this in VIR before `strided-indexes` runs:

```rust hl_lines="11-13 22"
func @_Z6columnPKdll %s0 {
b0:
  v0:ptr = param 0.0
  v1:i64 = param 1.0
  v2:i64 = param 2.0
  v3:i32 = icmp.sgt v2, 0
  brif v3, b2, b1
b1:
  br b6(0x0p+0)
b2:
  br b3(0, 0x0p+0)
b3(v4:i64, v5:f64):
  v6:i64 = mul v4, v1 nsw
  v7:i64 = mul v6, 8 nsw
  v8:ptr = ptradd v0, v7
  v9:f64 = load.8 v8 align 8 tag 7
  v10:f64 = fadd v5, v9
  v11:i64 = add v4, 1 nsw
  v12:i32 = icmp.slt v11, v2
  brif v12, b4, b5
b4:
  br b3(v11, v10)
b5:
  br b6(v10)
b6(v13:f64):
  ret v13
}
```

And after:

```rust hl_lines="11-12 21-22"
func @_Z6columnPKdll %s0 {
b0:
  v0:ptr = param 0.0
  v1:i64 = param 1.0
  v2:i64 = param 2.0
  v3:i32 = icmp.sgt v2, 0
  brif v3, b2, b1
b1:
  br b6(0x0p+0)
b2:
  br b3(0, 0x0p+0, 0)
b3(v4:i64, v5:f64, v6:i64):
  v7:i64 = mul v6, 8 nsw
  v8:ptr = ptradd v0, v7
  v9:f64 = load.8 v8 align 8 tag 7
  v10:f64 = fadd v5, v9
  v11:i64 = add v4, 1 nsw
  v12:i32 = icmp.slt v11, v2
  brif v12, b4, b5
b4:
  v13:i64 = add v6, v1
  br b3(v11, v10, v13)
b5:
  br b6(v10)
b6(v14:f64):
  ret v14
}
```

## Notes

The stride may be any number that the loop doesn't change.

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-strided-indexes`.

## Source

The pass is in [`src/vir/pass/strided-indexes.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/strided-indexes.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/strided-indexes`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/strided-indexes).
