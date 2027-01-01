# `switch-tree`

`switch-tree` splits a `switch` whose cases lie far apart. It searches by halves, and uses a jump table where cases are close together.

From `-O1`, cases that all lead to one place and lie within a word become a bit test: one comparison with the last case, then one bit of a constant.

## Example

```cpp
void a(), b(), c(), d();

void f(int x) {
  switch (x) {
  case 1: a(); break;
  case 100: b(); break;
  case 5000: c(); break;
  case 90000: d(); break;
  }
}
```

Compiled with `-O2`, the function looks like this in VIR before `switch-tree` runs:

```rust hl_lines="5 7-8 10 16"
func @_Z1fi %s0 {
b0:
  v0:i64 = param 0.0
  v1:i32 = trunc v0
  switch v1, b5 [1: b1, 100: b2, 5000: b3, 90000: b4]
b1:
  call @_Z1av %s1 ()
  br b5
b2:
  call @_Z1bv %s1 ()
  br b5
b3:
  call @_Z1cv %s1 ()
  br b5
b4:
  call @_Z1dv %s1 ()
  br b5
b5:
  ret
}
```

And after:

```rust hl_lines="5-6 8 10 16-21"
func @_Z1fi %s0 {
b0:
  v0:i64 = param 0.0
  v1:i32 = trunc v0
  v2:i32 = icmp.ult v1, 5000
  brif v2, b4, b1
b1:
  switch v1, b7 [5000: b3, 90000: b2]
b2:
  call @_Z1dv %s1 ()
  br b7
b3:
  call @_Z1cv %s1 ()
  br b7
b4:
  switch v1, b7 [1: b6, 100: b5]
b5:
  call @_Z1bv %s1 ()
  br b7
b6:
  call @_Z1av %s1 ()
  br b7
b7:
  ret
}
```

## When it runs

It runs at every level. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-switch-tree`.

## Source

The pass is in [`src/vir/pass/switch-tree.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/switch-tree.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/switch-tree`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/switch-tree).
