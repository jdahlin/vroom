# `float-parameters`

`float-parameters` keeps a floating-point number in a floating-point register while a loop carries it. A struct is copied as integers, so its `double` members would otherwise move to an integer register and back each round.

## Example

```c
struct pair { double re, im; };

int escapes(struct pair c, int most) {
  struct pair z = c;
  int i = 0;
  while (z.re * z.re + z.im * z.im <= 4.0 && i++ < most) {
    struct pair next = {z.re * z.re - z.im * z.im + c.re,
                        2 * z.re * z.im + c.im};
    z = next;
  }
  return i;
}
```

Compiled as C with `-O2`, the function looks like this in VIR before `float-parameters` runs:

```rust hl_lines="10"
func @escapes %s0 {
b0:
  v0:f64 = param 0.0
  v1:f64 = param 0.1
  v2:i64 = param 1.0
  v3:i32 = trunc v2
  v4:i64 = bitcast v0
  v5:i64 = bitcast v1
  br b1(v4, v5, 0)
b1(v6:i64, v7:i64, v8:i32):
  v9:f64 = bitcast v6
  v10:f64 = fmul v9, v9
  v11:f64 = bitcast v7
  v12:f64 = fmul v11, v11
  v13:f64 = fadd v10, v12
  v14:i32 = fcmp.ole v13, 0x1p+2
  brif v14, b2, b4
b2:
  v15:i32 = add v8, 1 nsw
  v16:i32 = icmp.sge v8, v3
  brif v16, b5, b3
b3:
  v17:f64 = fsub v10, v12
  v18:f64 = fadd v17, v0
  v19:f64 = fmul 0x1p+1, v9
  v20:f64 = fmul v19, v11
  v21:f64 = fadd v20, v1
  v22:i64 = bitcast v18
  v23:i64 = bitcast v21
  br b1(v22, v23, v15) finite
b4:
  br b6(v8)
b5:
  br b6(v15)
b6(v24:i32):
  v25:i64 = ext.4u v24
  ret v25
}
```

And after:

```rust hl_lines="10-12"
func @escapes %s0 {
b0:
  v0:f64 = param 0.0
  v1:f64 = param 0.1
  v2:i64 = param 1.0
  v3:i32 = trunc v2
  v4:i64 = bitcast v0
  v5:i64 = bitcast v1
  br b1(v0, v1, 0)
b1(v6:f64, v7:f64, v8:i32):
  v9:i64 = bitcast v6
  v10:i64 = bitcast v7
  v11:f64 = bitcast v9
  v12:f64 = fmul v11, v11
  v13:f64 = bitcast v10
  v14:f64 = fmul v13, v13
  v15:f64 = fadd v12, v14
  v16:i32 = fcmp.ole v15, 0x1p+2
  brif v16, b2, b4
b2:
  v17:i32 = add v8, 1 nsw
  v18:i32 = icmp.sge v8, v3
  brif v18, b5, b3
b3:
  v19:f64 = fsub v12, v14
  v20:f64 = fadd v19, v0
  v21:f64 = fmul 0x1p+1, v11
  v22:f64 = fmul v21, v13
  v23:f64 = fadd v22, v1
  v24:i64 = bitcast v20
  v25:i64 = bitcast v23
  br b1(v20, v23, v17) finite
b4:
  br b6(v8)
b5:
  br b6(v17)
b6(v26:i32):
  v27:i64 = ext.4u v26
  ret v27
}
```

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-float-parameters`.

## Source

The pass is in [`src/vir/pass/float-parameters.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/float-parameters.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/float-parameters`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/float-parameters).
