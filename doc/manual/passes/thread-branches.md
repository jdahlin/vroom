# `thread-branches`

`thread-branches` skips a test whose answer is known from an earlier branch. Control goes straight to where the test would have sent it.

## Example

```cpp
void before(), after(), work();

void f(bool verbose) {
  if (verbose)
    before();
  else
    work();
  if (verbose)
    after();
}
```

Compiled with `-O2`, the function looks like this in VIR before `thread-branches` runs:

```rust hl_lines="14-18"
func @_Z1fb %s0 {
b0:
  v0:i64 = param 0.0 byte
  v1:i32 = trunc v0
  v2:i32 = ext.1u v1
  brif v2, b1, b2
b1:
  call @_Z6beforev %s1 ()
  br b3
b2:
  call @_Z4workv %s1 ()
  br b3
b3:
  brif v2, b4, b5
b4:
  call @_Z5afterv %s1 ()
  br b5
b5:
  ret
}
```

And after:

```rust hl_lines="9"
func @_Z1fb %s0 {
b0:
  v0:i64 = param 0.0 byte
  v1:i32 = trunc v0
  v2:i32 = ext.1u v1
  brif v2, b1, b2
b1:
  call @_Z6beforev %s1 ()
  call @_Z5afterv %s1 ()
  br b3
b2:
  call @_Z4workv %s1 ()
  br b3
b3:
  ret
}
```

## Notes

An earlier comparison also answers a different one of the same number with a constant. Behind `if (i >= 0)` a test `i != -4` is always true, and behind `if (a < 5)` so is `a < 9`.

The pass copies up to 8 instructions that stand in front of the skipped test.

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-thread-branches`.

## Source

The pass is in [`src/vir/pass/thread-branches.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/thread-branches.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/thread-branches`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/thread-branches).
