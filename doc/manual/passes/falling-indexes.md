# `falling-indexes`

`falling-indexes` lets an index such as `k - i` count down by itself. x86-64 would otherwise copy `k` each round to subtract from it.

## Example

```cpp
double reversed(const double *a, const double *b, long k, long n) {
  double s = 0;
  for (long i = 0; i < n; i++)
    s += a[i] * b[k - i];
  return s;
}
```

Compiled with `-O1`, the function looks like this in VIR before `falling-indexes` runs:

```rust hl_lines="12-13 17 27"
func @_Z8reversedPKdS0_ll %s0 {
b0:
  v0:ptr = param 0.0
  v1:ptr = param 1.0
  v2:i64 = param 2.0
  v3:i64 = param 3.0
  v4:i32 = icmp.sgt v3, 0
  brif v4, b2, b1
b1:
  br b6(0x0p+0)
b2:
  br b3(0, 0x0p+0)
b3(v5:i64, v6:f64):
  v7:i64 = mul v5, 8 nsw
  v8:ptr = ptradd v0, v7
  v9:f64 = load.8 v8 align 8 tag 7
  v10:i64 = sub v2, v5 nsw
  v11:i64 = mul v10, 8 nsw
  v12:ptr = ptradd v1, v11
  v13:f64 = load.8 v12 align 8 tag 7
  v14:f64 = fmul v9, v13
  v15:f64 = fadd v6, v14
  v16:i64 = add v5, 1 nsw
  v17:i32 = icmp.slt v16, v3
  brif v17, b4, b5
b4:
  br b3(v16, v15)
b5:
  br b6(v15)
b6(v18:f64):
  ret v18
}
```

And after:

```rust hl_lines="12-13 26-27"
func @_Z8reversedPKdS0_ll %s0 {
b0:
  v0:ptr = param 0.0
  v1:ptr = param 1.0
  v2:i64 = param 2.0
  v3:i64 = param 3.0
  v4:i32 = icmp.sgt v3, 0
  brif v4, b2, b1
b1:
  br b6(0x0p+0)
b2:
  br b3(0, 0x0p+0, v2)
b3(v5:i64, v6:f64, v7:i64):
  v8:i64 = mul v5, 8 nsw
  v9:ptr = ptradd v0, v8
  v10:f64 = load.8 v9 align 8 tag 7
  v11:i64 = mul v7, 8 nsw
  v12:ptr = ptradd v1, v11
  v13:f64 = load.8 v12 align 8 tag 7
  v14:f64 = fmul v10, v13
  v15:f64 = fadd v6, v14
  v16:i64 = add v5, 1 nsw
  v17:i32 = icmp.slt v16, v3
  brif v17, b4, b5
b4:
  v18:i64 = add v7, -1
  br b3(v16, v15, v18)
b5:
  br b6(v15)
b6(v19:f64):
  ret v19
}
```

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for x86-64.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-falling-indexes`.

## Source

The pass is in [`src/vir/pass/falling-indexes.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/falling-indexes.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/falling-indexes`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/falling-indexes).
