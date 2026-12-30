# `count-down`

`count-down` lets a counter that only the loop's test reads count down to zero. The subtraction sets the processor's flags, so the comparison goes away, and so does the register for the bound.

## Example

```cpp
void tick();

void repeat(int n) {
  for (int i = 0; i < n; i++)
    tick();
}
```

Compiled with `-O2`, the function looks like this in VIR before `count-down` runs:

```rust hl_lines="10 13-14"
func @_Z6repeati %s0 {
b0:
  v0:i64 = param 0.0
  v1:i32 = trunc v0
  v2:i32 = icmp.sgt v1, 0
  brif v2, b2, b1
b1:
  br b6
b2:
  br b3(0)
b3(v3:i32):
  call @_Z4tickv %s1 ()
  v4:i32 = add v3, 1 nsw
  v5:i32 = icmp.slt v4, v1
  brif v5, b4, b5
b4:
  br b3(v4)
b5:
  br b6
b6:
  ret
}
```

And after:

```rust hl_lines="10 13-14"
func @_Z6repeati %s0 {
b0:
  v0:i64 = param 0.0
  v1:i32 = trunc v0
  v2:i32 = icmp.sgt v1, 0
  brif v2, b2, b1
b1:
  br b6
b2:
  br b3(v1)
b3(v3:i32):
  call @_Z4tickv %s1 ()
  v4:i32 = add v3, -1
  v5:i32 = icmp.ne v4, 0
  brif v5, b4, b5
b4:
  br b3(v4)
b5:
  br b6
b6:
  ret
}
```

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-count-down`.

## Source

The pass is in [`src/vir/pass/count-down.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/count-down.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/count-down`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/count-down).
