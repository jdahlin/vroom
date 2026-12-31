# `dead-params`

`dead-params` removes a block parameter that nothing reads, together with the values that every jump passes to it.

## Example

```cpp
extern float a[1000];

float *walk(float *p, int n) {
  int unused = 0;
  float *q = p;
  for (int i = 0; i < n; i++) {
    unused += 3;
    q++;
    *p += 1;
  }
  return p;
}
```

Compiled with `-O1`, the function looks like this in VIR before `dead-params`, which runs here as `dead-params-again`, does its work:

```rust hl_lines="14-15 20-21 24"
func @_Z4walkPfi %s0 {
b0:
  v0:ptr = param 0.0
  v1:i64 = param 1.0
  v2:i32 = trunc v1
  v3:i32 = icmp.sgt v2, 0
  brif v3, b2, b1
b1:
  br b6
b2:
  v4:f32 = load.4 v0 align 4 tag 6
  v5:i64 = ext.4s v2
  v6:i64 = mul v5, 4
  br b3(0, v0, v4, 0)
b3(v7:i32, v8:ptr, v9:f32, v10:i64):
  v11:i32 = icmp.slt v10, v6
  brif v11, b4, b5
b4:
  v12:i32 = add v7, 3 nsw
  v13:ptr = ptradd v0, v10
  v14:ptr = ptradd v13, 4
  v15:f32 = fadd v9, 0x1p+0
  v16:i64 = add v10, 4
  br b3(v12, v14, v15, v16) finite
b5:
  store.4 v0, v9 align 4 tag 6
  br b6
b6:
  ret v0
}
```

And after:

```rust hl_lines="14-15 22"
func @_Z4walkPfi %s0 {
b0:
  v0:ptr = param 0.0
  v1:i64 = param 1.0
  v2:i32 = trunc v1
  v3:i32 = icmp.sgt v2, 0
  brif v3, b2, b1
b1:
  br b6
b2:
  v4:f32 = load.4 v0 align 4 tag 6
  v5:i64 = ext.4s v2
  v6:i64 = mul v5, 4
  br b3(0, v4, 0)
b3(v7:i32, v8:f32, v9:i64):
  v10:i32 = icmp.slt v9, v6
  brif v10, b4, b5
b4:
  v11:i32 = add v7, 3 nsw
  v12:f32 = fadd v8, 0x1p+0
  v13:i64 = add v9, 4
  br b3(v11, v12, v13) finite
b5:
  store.4 v0, v8 align 4 tag 6
  br b6
b6:
  ret v0
}
```

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

It runs more than once, and each place in the pipeline has a name of its own: `dead-params` and `dead-params-again`. [The order of the passes](../passes.md#order) shows each of them in its place.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-dead-params,-dead-params-again`.

## Source

The pass is in [`src/vir/pass/dead-params.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/dead-params.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/dead-params`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/dead-params).
