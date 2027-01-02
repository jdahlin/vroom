# `tested-values`

`tested-values` uses what a comparison has just shown. Behind `n == 5`, every use of `n` is the constant 5. Behind `n != 5`, a `switch (n)` has no `case 5`.

## Example

```cpp
void take(const char *first, long length);

void length(const char *first, long count) {
  if (count == 20)
    take(first, count);
}
```

Compiled with `-O2`, the function looks like this in VIR before `tested-values` runs:

```rust hl_lines="8"
func @_Z6lengthPKcl %s0 {
b0:
  v0:ptr = param 0.0
  v1:i64 = param 1.0
  v2:i32 = icmp.eq v1, 20
  brif v2, b1, b2
b1:
  call @_Z4takePKcl %s0 (v0, v1)
  br b2
b2:
  ret
}
```

And after:

```rust hl_lines="8"
func @_Z6lengthPKcl %s0 {
b0:
  v0:ptr = param 0.0
  v1:i64 = param 1.0
  v2:i32 = icmp.eq v1, 20
  brif v2, b1, b2
b1:
  call @_Z4takePKcl %s0 (v0, 20:i64)
  br b2
b2:
  ret
}
```

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-tested-values`.

## Source

The pass is in [`src/vir/pass/tested-values.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/tested-values.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/tested-values`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/tested-values).
