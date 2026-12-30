# `cold-blocks`

`cold-blocks` marks the blocks that always end in a trap or a call that doesn't return. The code generator puts them last, so that the usual path runs straight on.

## Example

```c
int get(const int *p, unsigned long i, unsigned long n) {
  if (i >= n)
    __builtin_trap();
  return p[i];
}
```

Compiled as C with `-O2`, the function looks like this in VIR before `cold-blocks` runs:

```rust hl_lines="8"
func @get %s0 {
b0:
  v0:ptr = param 0.0
  v1:i64 = param 1.0
  v2:i64 = param 2.0
  v3:i32 = icmp.ult v1, v2
  brif v3, b2, b1
b1:
  trap
b2:
  v4:i64 = mul v1, 4
  v5:ptr = ptradd v0, v4
  v6:i64 = load.4u v5 align 4 tag 3
  ret v6
}
```

And after:

```rust hl_lines="8"
func @get %s0 {
b0:
  v0:ptr = param 0.0
  v1:i64 = param 1.0
  v2:i64 = param 2.0
  v3:i32 = icmp.ult v1, v2
  brif v3, b2, b1
b1 cold:
  trap
b2:
  v4:i64 = mul v1, 4
  v5:ptr = ptradd v0, v4
  v6:i64 = load.4u v5 align 4 tag 3
  ret v6
}
```

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-cold-blocks`.

## Source

The pass is in [`src/vir/pass/cold-blocks.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/cold-blocks.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/cold-blocks`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/cold-blocks).
