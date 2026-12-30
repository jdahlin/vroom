# `narrow-parameters`

`narrow-parameters` keeps a value in 32 bits when a loop carries it in 64 and only the lower half is ever read. The conversions back and forth go away.

## Example

```cpp
unsigned gcd(unsigned a, unsigned b) {
  if (b == 0)
    return a;
  return gcd(b, a % b);
}
```

Compiled with `-O2`, the function looks like this in VIR before `narrow-parameters` runs:

```rust hl_lines="5-6 9 17"
func @_Z3gcdjj %s0 {
b0:
  v0:i64 = param 0.0
  v1:i64 = param 1.0
  br b1(v0, v1)
b1(v2:i64, v3:i64):
  v4:i32 = trunc v2
  v5:i32 = trunc v3
  v6:i64 = ext.4u v5
  v7:i32 = icmp.eq v5, 0
  brif v7, b2, b3
b2:
  v8:i64 = ext.4u v4
  ret v8
b3:
  v9:i32 = urem v4, v5
  v10:i64 = ext.4u v9
  br b1(v6, v10)
}
```

And after:

```rust hl_lines="7-8"
func @_Z3gcdjj %s0 {
b0:
  v0:i64 = param 0.0
  v1:i64 = param 1.0
  v2:i32 = trunc v0
  v3:i32 = trunc v1
  br b1(v2, v3)
b1(v4:i32, v5:i32):
  v6:i32 = icmp.eq v5, 0
  brif v6, b2, b3
b2:
  v7:i64 = ext.4u v4
  ret v7
b3:
  v8:i32 = urem v4, v5
  br b1(v5, v8)
}
```

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-narrow-parameters`.

## Source

The pass is in [`src/vir/pass/narrow-parameters.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/narrow-parameters.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/narrow-parameters`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/narrow-parameters).
