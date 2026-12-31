# `default-cases`

`default-cases` drops a `case` that does what `default` does for the same value. Hand-written copies often have one case for each small size and one call for the rest.

## Example

```cpp
void copy(void *to, const void *from, unsigned long size) {
  switch (size) {
  case 0: return;
  case 1: __builtin_memcpy(to, from, 1); return;
  case 2: __builtin_memcpy(to, from, 2); return;
  default: __builtin_memcpy(to, from, size); return;
  }
}
```

Compiled with `-O2`, the function looks like this in VIR before `default-cases` runs:

```rust hl_lines="6 8-13"
func @_Z4copyPvPKvm %s0 {
b0:
  v0:ptr = param 0.0
  v1:ptr = param 1.0
  v2:i64 = param 2.0
  switch v2, b4 [0: b1, 1: b2, 2: b3]
b1:
  ret
b2:
  memcpy v0, v1, 1
  ret
b3:
  memcpy v0, v1, 2
  ret
b4:
  v3:ptr = call @memcpy %s1 (v0, v1, v2)
  ret
}
```

And after:

```rust hl_lines="6"
func @_Z4copyPvPKvm %s0 {
b0:
  v0:ptr = param 0.0
  v1:ptr = param 1.0
  v2:i64 = param 2.0
  switch v2, b2 [0: b1]
b1:
  ret
b2:
  v3:ptr = call @memcpy %s1 (v0, v1, v2)
  ret
}
```

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-default-cases`.

## Source

The pass is in [`src/vir/pass/default-cases.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/default-cases.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/default-cases`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/default-cases).
