# `widen-counters`

`widen-counters` counts in 64 bits when a loop extends its `int` counter to 64 bits each round to index with it.

## Example

```cpp
int same_until(const int *a, const int *b, int n) {
  int i = n;
  while (i != 0 && a[i - 1] == b[i - 1])
    i--;
  return i;
}
```

Compiled with `-O2`, the function looks like this in VIR before `widen-counters` runs:

```rust hl_lines="8 12-13"
func @_Z10same_untilPKiS0_i %s0 {
b0:
  v0:ptr = param 0.0
  v1:ptr = param 1.0
  v2:i64 = param 2.0
  v3:i32 = trunc v2
  br b1(v3)
b1(v4:i32):
  v5:i32 = icmp.ne v4, 0
  brif v5, b2, b4
b2:
  v6:i32 = sub v4, 1 nsw
  v7:i64 = ext.4s v6
  v8:i64 = mul v7, 4 nsw
  v9:ptr = ptradd v0, v8
  v10:i32 = load.4u v9 align 4 tag 3
  v11:ptr = ptradd v1, v8
  v12:i32 = load.4u v11 align 4 tag 3
  v13:i32 = icmp.eq v10, v12
  brif v13, b3, b4
b3:
  br b1(v6) finite
b4:
  v14:i64 = ext.4u v4
  ret v14
}
```

And after:

```rust hl_lines="7 9-10 14 25"
func @_Z10same_untilPKiS0_i %s0 {
b0:
  v0:ptr = param 0.0
  v1:ptr = param 1.0
  v2:i64 = param 2.0
  v3:i32 = trunc v2
  v4:i64 = ext.4s v3
  br b1(v4)
b1(v5:i64):
  v6:i32 = trunc v5
  v7:i32 = icmp.ne v6, 0
  brif v7, b2, b4
b2:
  v8:i64 = sub v5, 1
  v9:i64 = mul v8, 4 nsw
  v10:ptr = ptradd v0, v9
  v11:i32 = load.4u v10 align 4 tag 3
  v12:ptr = ptradd v1, v9
  v13:i32 = load.4u v12 align 4 tag 3
  v14:i32 = icmp.eq v11, v13
  brif v14, b3, b4
b3:
  br b1(v8) finite
b4:
  v15:i32 = trunc v5
  v16:i64 = ext.4u v15
  ret v16
}
```

## Notes

Overflow of a signed counter is undefined, which is what allows this. With `-fwrapv`, or an `unsigned` counter, the loop may keep its extension.

An inner loop's counter that starts from the outer loop's is also widened when only the code after the inner loop extends it.

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for x86-64 and arm64.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-widen-counters`.

## Source

The pass is in [`src/vir/pass/widen-counters.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/widen-counters.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/widen-counters`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/widen-counters).
