# `wide-products`

`wide-products` gets both halves of a 128-bit product from one multiplication.

## Example

```cpp
unsigned long mix(unsigned long a, unsigned long b) {
  unsigned __int128 p = (unsigned __int128)a * b;
  return (unsigned long)p ^ (unsigned long)(p >> 64);
}
```

Compiled with `-O2`, the function looks like this in VIR before `wide-products` runs:

```rust hl_lines="5-6"
func @_Z3mixmm %s0 {
b0:
  v0:i64 = param 0.0
  v1:i64 = param 1.0
  v2:i64 = mul v0, v1
  v3:i64 = umulhi v0, v1
  v4:i64 = xor v2, v3
  ret v4
}
```

And after:

```rust hl_lines="5-7"
func @_Z3mixmm %s0 {
b0:
  v0:i64 = param 0.0
  v1:i64 = param 1.0
  v2:multi = umulwide v0, v1
  v3:i64 = proj v2, 0
  v4:i64 = proj v2, 1
  v5:i64 = xor v3, v4
  ret v5
}
```

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for x86-64.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-wide-products`.

## Source

The pass is in [`src/vir/pass/wide-products.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/wide-products.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/wide-products`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/wide-products).
