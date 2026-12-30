# `rotate-form`

`rotate-form` recognizes a rotation that's written as two shifts, and uses the processor's rotate instruction.

## Example

```cpp
unsigned rotate(unsigned x) {
  return x << 7 | x >> 25;
}
```

Compiled with `-O2`, the function looks like this in VIR before `rotate-form` runs:

```rust hl_lines="5-7"
func @_Z6rotatej %s0 {
b0:
  v0:i64 = param 0.0
  v1:i32 = trunc v0
  v2:i32 = shl v1, 7
  v3:i32 = lshr v1, 25
  v4:i32 = or v2, v3
  v5:i64 = ext.4u v4
  ret v5
}
```

And after:

```rust hl_lines="5"
func @_Z6rotatej %s0 {
b0:
  v0:i64 = param 0.0
  v1:i32 = trunc v0
  v2:i32 = rotl v1, 7
  v3:i64 = ext.4u v2
  ret v3
}
```

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for x86-64.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-rotate-form`.

## Source

The pass is in [`src/vir/pass/rotate-form.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/rotate-form.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/rotate-form`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/rotate-form).
