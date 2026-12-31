# `null-checks`

`null-checks` removes a test for null when the program has already read or written through the pointer. Such an access is undefined for a null pointer, so the test can't succeed.

## Example

```cpp
void none();

int read(int *p) {
  int x = *p;
  if (!p)
    none();
  return x;
}
```

Compiled with `-O2`, the function looks like this in VIR before `null-checks` runs:

```rust hl_lines="5-6"
func @_Z4readPi %s0 {
b0:
  v0:ptr = param 0.0
  v1:i64 = load.4u v0 align 4 tag 3
  v2:i32 = icmp.eq v0, 0x0
  brif v2, b1, b2
b1:
  call @_Z4nonev %s1 ()
  br b2
b2:
  ret v1
}
```

And after:

```rust hl_lines="5"
func @_Z4readPi %s0 {
b0:
  v0:ptr = param 0.0
  v1:i64 = load.4u v0 align 4 tag 3
  brif 0:i32, b1, b2
b1:
  call @_Z4nonev %s1 ()
  br b2
b2:
  ret v1
}
```

## Notes

If your program can have something at address zero, as a kernel can, use `-fno-delete-null-pointer-checks`.

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

To turn it off, use [`-fno-delete-null-pointer-checks`](../options/null-pointer-checks.md).

## Source

The pass is in [`src/vir/pass/null-checks.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/null-checks.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/null-checks`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/null-checks).
