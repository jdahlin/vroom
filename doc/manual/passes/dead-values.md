# `dead-values`

`dead-values` removes the instructions whose results nothing reads any more, once the other passes are done.

## Example

```c
unsigned long long rest(int x) {
  unsigned long long s = 1 << x;
  return 4897637220ULL % s;
}
```

Compiled as C with `-O2`, the function looks like this in VIR before `dead-values` runs:

```rust hl_lines="4"
func @rest %s0 {
b0:
  v0:i64 = param 0.0
  v1:i32 = trunc v0
  v2:i32 = shl 1, v0
  v3:i64 = ext.4s v2
  v4:i64 = urem 4897637220, v3
  ret v4
}
```

And after:

```rust
func @rest %s0 {
b0:
  v0:i64 = param 0.0
  v1:i32 = shl 1, v0
  v2:i64 = ext.4s v1
  v3:i64 = urem 4897637220, v2
  ret v3
}
```

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-dead-values`.

## Source

The pass is in [`src/vir/dead-values.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/dead-values.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/dead-values`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/dead-values).
