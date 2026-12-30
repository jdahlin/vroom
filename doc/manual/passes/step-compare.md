# `step-compare`

`step-compare` compares a counter after its step instead of before. The processor's flags from the subtraction are then the answer.

## Example

```cpp
int consume(int);

int drain(int n) {
  int s = 0;
  while (n--)
    s += consume(n);
  return s;
}
```

Compiled with `-O2`, the function looks like this in VIR before `step-compare` runs:

```rust hl_lines="6 18"
func @_Z5draini %s0 {
b0:
  v0:i64 = param 0.0
  v1:i32 = trunc v0
  v2:i32 = sub v1, 1 nsw
  v3:i32 = icmp.ne v1, 0
  brif v3, b2, b1
b1:
  br b6(0)
b2:
  br b3(v2, 0)
b3(v4:i32, v5:i32):
  v6:i64 = ext.4u v4
  v7:i64 = call @_Z7consumei %s0 (v6)
  v8:i32 = trunc v7
  v9:i32 = add v5, v8 nsw
  v10:i32 = sub v4, 1 nsw
  v11:i32 = icmp.ne v4, 0
  brif v11, b4, b5
b4:
  br b3(v10, v9)
b5:
  br b6(v9)
b6(v12:i32):
  v13:i64 = ext.4u v12
  ret v13
}
```

And after:

```rust hl_lines="6 18"
func @_Z5draini %s0 {
b0:
  v0:i64 = param 0.0
  v1:i32 = trunc v0
  v2:i32 = sub v1, 1 nsw
  v3:i32 = icmp.ne v2, -1
  brif v3, b2, b1
b1:
  br b6(0)
b2:
  br b3(v2, 0)
b3(v4:i32, v5:i32):
  v6:i64 = ext.4u v4
  v7:i64 = call @_Z7consumei %s0 (v6)
  v8:i32 = trunc v7
  v9:i32 = add v5, v8 nsw
  v10:i32 = sub v4, 1 nsw
  v11:i32 = icmp.ne v10, -1
  brif v11, b4, b5
b4:
  br b3(v10, v9)
b5:
  br b6(v9)
b6(v12:i32):
  v13:i64 = ext.4u v12
  ret v13
}
```

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-step-compare`.

## Source

The pass is in [`src/vir/pass/step-compare.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/step-compare.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/step-compare`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/step-compare).
