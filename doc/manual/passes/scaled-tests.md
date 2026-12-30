# `scaled-tests`

`scaled-tests` changes a loop's test of a multiple of its counter into a test of the counter. Later loop passes can then see how many rounds there are.

## Example

```cpp
unsigned walk(const unsigned *p) {
  unsigned s = 0;
  for (unsigned k = 1; 4 * k < 128; ++k)
    s = s * 3 + p[k];
  return s;
}
```

Compiled with `-O2`, the function looks like this in VIR before `scaled-tests` runs:

```rust hl_lines="7-8"
func @_Z4walkPKj %s0 {
b0:
  v0:ptr = param 0.0
  br b1(0, 1)
b1(v1:i32, v2:i32):
  v3:i64 = ext.4u v2
  v4:i32 = mul v2, 4
  v5:i32 = icmp.ult v4, 128
  brif v5, b2, b4
b2:
  v6:i32 = mul v1, 3
  v7:i64 = mul v3, 4 nsw
  v8:ptr = ptradd v0, v7
  v9:i32 = load.4u v8 align 4 tag 3
  v10:i32 = add v6, v9
  br b3
b3:
  v11:i32 = add v2, 1
  br b1(v10, v11) finite
b4:
  v12:i64 = ext.4u v1
  ret v12
}
```

And after:

```rust hl_lines="7"
func @_Z4walkPKj %s0 {
b0:
  v0:ptr = param 0.0
  br b1(0, 1)
b1(v1:i32, v2:i32):
  v3:i64 = ext.4u v2
  v4:i32 = icmp.ult v2, 32
  brif v4, b2, b4
b2:
  v5:i32 = mul v1, 3
  v6:i64 = mul v3, 4 nsw
  v7:ptr = ptradd v0, v6
  v8:i32 = load.4u v7 align 4 tag 3
  v9:i32 = add v5, v8
  br b3
b3:
  v10:i32 = add v2, 1
  br b1(v9, v10) finite
b4:
  v11:i64 = ext.4u v1
  ret v11
}
```

## Notes

The pass makes sure that the multiplication can't wrap around: the counter has to start at a constant and grow by a constant.

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-scaled-tests`.

## Source

The pass is in [`src/vir/pass/scaled-tests.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/scaled-tests.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/scaled-tests`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/scaled-tests).
