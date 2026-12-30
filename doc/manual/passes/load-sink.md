# `load-sink`

`load-sink` moves a load to right before the one instruction that uses its value. On x86-64, the two then become one instruction, as in `addl (%rdi), %eax`.

## Example

```cpp
int f(const int *p, const int *q, int x) {
  int a = *p, b = *q;
  return (x * b) ^ a;
}
```

Compiled with `-O2`, the function looks like this in VIR before `load-sink` runs:

```rust hl_lines="9"
func @_Z1fPKiS0_i %s0 {
b0:
  v0:ptr = param 0.0
  v1:ptr = param 1.0
  v2:i64 = param 2.0
  v3:i32 = trunc v2
  v4:i32 = load.4u v0 align 4 tag 3
  v5:i32 = load.4u v1 align 4 tag 3
  v6:i32 = mul v3, v5 nsw
  v7:i32 = xor v6, v4
  v8:i64 = ext.4u v7
  ret v8
}
```

And after:

```rust hl_lines="8"
func @_Z1fPKiS0_i %s0 {
b0:
  v0:ptr = param 0.0
  v1:ptr = param 1.0
  v2:i64 = param 2.0
  v3:i32 = trunc v2
  v4:i32 = load.4u v1 align 4 tag 3
  v5:i32 = mul v3, v4 nsw
  v6:i32 = load.4u v0 align 4 tag 3
  v7:i32 = xor v5, v6
  v8:i64 = ext.4u v7
  ret v8
}
```

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for x86-64.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-load-sink`.

## Source

The pass is in [`src/vir/pass/load-sink.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/load-sink.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/load-sink`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/load-sink).
