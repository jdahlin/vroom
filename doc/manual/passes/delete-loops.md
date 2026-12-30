# `delete-loops`

`delete-loops` removes a loop that has no effect. When a value from the loop is read later, and it grows by the same amount each round, the pass computes it directly.

## Example

```cpp
unsigned triple(unsigned n) {
  unsigned s = 0;
  for (unsigned i = 0; i < n; i++)
    s += 3;
  return s;
}
```

Compiled with `-O2`, the function looks like this in VIR before `delete-loops`, which runs here as `delete-loops-again`, does its work:

```rust hl_lines="5-8 10-12"
func @_Z6triplej %s0 {
b0:
  v0:i64 = param 0.0
  v1:i32 = trunc v0
  br b1(0, 0)
b1(v2:i32, v3:i32):
  v4:i32 = icmp.ult v3, v1
  brif v4, b2, b3
b2:
  v5:i32 = add v2, 3
  v6:i32 = add v3, 1
  br b1(v5, v6) finite
b3:
  v7:i64 = ext.4u v2
  ret v7
}
```

And after:

```rust hl_lines="5 7-12"
func @_Z6triplej %s0 {
b0:
  v0:i64 = param 0.0
  v1:i32 = trunc v0
  br b1
b1:
  v2:i32 = sub v1, 0
  v3:i32 = icmp.ult 0, v1
  v4:i32 = select v3, v2, 0
  v5:i32 = mul v4, 3
  v6:i32 = add 0, v5
  br b2
b2:
  v7:i64 = ext.4u v6
  ret v7
}
```

## Notes

The loop has to be one that ends. In C11 and in C++11 and later, a loop whose condition isn't a constant may be taken to end; `-fno-finite-loops` turns that off.

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

It runs more than once, and each place in the pipeline has a name of its own: `delete-loops`, `delete-loops-again`, and `delete-loops-hoisted`. [The order of the passes](../passes.md#order) shows each of them in its place.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-delete-loops,-delete-loops-again,-delete-loops-hoisted`.

## Source

The pass is in [`src/vir/pass/delete-loops.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/delete-loops.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/delete-loops`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/delete-loops).
