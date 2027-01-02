# `branch-sink`

`branch-sink` computes a value on the one way out of a branch that needs it.

## Example

```cpp
void use(long);

void f(int x, int y) {
  long product = (long)x * y;
  if (x > 10)
    use(product);
}
```

Compiled with `-O2`, the function looks like this in VIR before `branch-sink` runs:

```rust hl_lines="10-12"
func @_Z1fii %s0 {
b0:
  v0:i64 = param 0.0
  v1:i64 = param 1.0
  v2:i32 = trunc v0
  v3:i32 = trunc v1
  v4:i64 = ext.4s v2
  v5:i64 = ext.4s v3
  v6:i64 = mul v4, v5 nsw
  v7:i32 = icmp.sgt v2, 10
  brif v7, b1, b2
b1:
  call @_Z3usel %s1 (v6)
  br b2
b2:
  ret
}
```

And after:

```rust hl_lines="6-8"
func @_Z1fii %s0 {
b0:
  v0:i64 = param 0.0
  v1:i64 = param 1.0
  v2:i32 = trunc v0
  v3:i32 = icmp.sgt v2, 10
  brif v3, b1, b2
b1:
  v4:i32 = trunc v1
  v5:i64 = ext.4s v2
  v6:i64 = ext.4s v4
  v7:i64 = mul v5, v6 nsw
  call @_Z3usel %s1 (v7)
  br b2
b2:
  ret
}
```

## Notes

On arm64, a comparison that only the branch of its own block reads also moves, to right before the branch. With a store between the two, it would otherwise become a number that the branch compares again. For the same reason, a comparison moves to right before the first select that it decides if there's another comparison or select between the two. `std::clamp` starts with both of its comparisons. Two comparisons that are joined with `and` or `or` move next to each other, so that the second can depend on the first.

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-branch-sink`.

## Source

The pass is in [`src/vir/pass/branch-sink.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/branch-sink.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/branch-sink`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/branch-sink).
