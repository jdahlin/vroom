# `unused-allocations`

`unused-allocations` removes memory that a function allocates and fills in but never reads. The allocation, the stores and the call that frees it all go.

## Example

```cpp
int answer() {
  int *p = new int(42);
  *p = 7;
  delete p;
  return 3;
}
```

Compiled with `-O2`, the function looks like this in VIR before `unused-allocations` runs:

```rust hl_lines="3-4 7-9 11"
func @_Z6answerv %s0 {
b0:
  v0:ptr = call @_Znwm %s1 (4:i64) allocation
  store.4 v0, 42:i32 align 4 tag 3
  br b1
b1:
  store.4 v0, 7:i32 align 4 tag 3
  v1:i32 = icmp.eq v0, 0x0
  brif v1, b3, b2
b2:
  call @_ZdlPvm %s2 (v0, 4:i64) allocation
  br b3
b3:
  v2:i64 = ext.4u 3:i32
  ret v2
}
```

And after:

```rust hl_lines="5"
func @_Z6answerv %s0 {
b0:
  br b1
b1:
  brif 0:i32, b3, b2
b2:
  br b3
b3:
  v0:i64 = ext.4u 3:i32
  ret v0
}
```

## Notes

It knows `malloc`, `calloc`, new-expressions and `__builtin_operator_new`. The C++ standard lets a compiler leave out the call that a new-expression makes, even when you've replaced `operator new`.

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

It runs more than once, and each place in the pipeline has a name of its own: `unused-allocations` and `unused-allocations-again`. [The order of the passes](../passes.md#order) shows each of them in its place.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-unused-allocations,-unused-allocations-again`.

## Source

The pass is in [`src/vir/pass/unused-allocations.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/unused-allocations.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/unused-allocations`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/unused-allocations).
