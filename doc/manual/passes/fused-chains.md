# `fused-chains`

`fused-chains` splits a fused multiply add back into two instructions when a loop carries the sum. On some processors an addition alone is faster, and each round waits for the round before.

## Example

```c
double dot(const double *a, const double *b, long n) {
  double s = 0;
  for (long i = 0; i < n; i++)
    s += a[i] * b[i];
  return s;
}
```

Compiled as C with `-O1 -march=znver5`, the function looks like this in VIR before `fused-chains` runs:

```rust hl_lines="19"
func @dot %s0 {
b0:
  v0:ptr = param 0.0
  v1:ptr = param 1.0
  v2:i64 = param 2.0
  v3:i32 = icmp.sle v2, 0
  brif v3, b1, b2
b1:
  br b6(0x0p+0)
b2:
  br b3(0, 0x0p+0)
b3(v4:i64, v5:f64):
  v6:i64 = mul v4, 8
  v7:ptr = ptradd v0, v6
  v8:f64 = load.8 v7 align 8 tag 7
  v9:i64 = mul v4, 8
  v10:ptr = ptradd v1, v9
  v11:f64 = load.8 v10 align 8 tag 7
  v12:f64 = fma v8, v11, v5 contracted
  v13:i64 = add v4, 1 nsw
  v14:i32 = icmp.sge v13, v2
  brif v14, b5, b4
b4:
  br b3(v13, v12)
b5:
  br b6(v12)
b6(v15:f64):
  ret v15
}
```

And after:

```rust hl_lines="19-20"
func @dot %s0 {
b0:
  v0:ptr = param 0.0
  v1:ptr = param 1.0
  v2:i64 = param 2.0
  v3:i32 = icmp.sle v2, 0
  brif v3, b1, b2
b1:
  br b6(0x0p+0)
b2:
  br b3(0, 0x0p+0)
b3(v4:i64, v5:f64):
  v6:i64 = mul v4, 8
  v7:ptr = ptradd v0, v6
  v8:f64 = load.8 v7 align 8 tag 7
  v9:i64 = mul v4, 8
  v10:ptr = ptradd v1, v9
  v11:f64 = load.8 v10 align 8 tag 7
  v12:f64 = fmul v8, v11
  v13:f64 = fadd v5, v12
  v14:i64 = add v4, 1 nsw
  v15:i32 = icmp.sge v14, v2
  brif v15, b5, b4
b4:
  br b3(v14, v13)
b5:
  br b6(v13)
b6(v16:f64):
  ret v16
}
```

## Notes

It runs for processors whose addition is faster than their fused multiply add, such as Zen 5.

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for x86-64.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-fused-chains`.

## Source

The pass is in [`src/vir/pass/fused-chains.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/fused-chains.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/fused-chains`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/fused-chains).
