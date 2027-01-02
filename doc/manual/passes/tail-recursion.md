# `tail-recursion`

`tail-recursion` turns a function's call to itself into a jump to its start, when the function does nothing more after the call. A recursion then needs no stack, however deep it goes.

## Example

```cpp
unsigned gcd(unsigned a, unsigned b) {
  if (b == 0)
    return a;
  return gcd(b, a % b);
}
```

Compiled with `-O2`, the function looks like this in VIR before `tail-recursion` runs:

```rust hl_lines="30-33"
func @_Z3gcdjj %s0 {
  slot $0 size 4 align 4
  slot $1 size 4 align 4
b0:
  v0:i64 = param 0.0
  v1:i64 = param 1.0
  v2:i32 = trunc v0
  store.4 $0, v2 align 4
  v3:i32 = trunc v1
  store.4 $1, v3 align 4
  v4:i64 = load.4u $1 align 4 tag 3
  v5:i32 = trunc v4
  v6:i32 = icmp.eq v5, 0
  brif v6, b1, b2
b1:
  v7:i64 = load.4u $0 align 4 tag 3
  v8:i32 = trunc v7
  v9:i64 = ext.4u v8
  ret v9
b2:
  v10:i64 = load.4u $1 align 4 tag 3
  v11:i32 = trunc v10
  v12:i64 = ext.4u v11
  v13:i64 = load.4u $0 align 4 tag 3
  v14:i32 = trunc v13
  v15:i64 = load.4u $1 align 4 tag 3
  v16:i32 = trunc v15
  v17:i32 = urem v14, v16
  v18:i64 = ext.4u v17
  v19:i64 = call @_Z3gcdjj %s0 (v12, v18)
  v20:i32 = trunc v19
  v21:i64 = ext.4u v20
  ret v21
}
```

And after:

```rust hl_lines="7-8 32"
func @_Z3gcdjj %s0 {
  slot $0 size 4 align 4
  slot $1 size 4 align 4
b0:
  v0:i64 = param 0.0
  v1:i64 = param 1.0
  br b1(v0, v1)
b1(v2:i64, v3:i64):
  v4:i32 = trunc v2
  store.4 $0, v4 align 4
  v5:i32 = trunc v3
  store.4 $1, v5 align 4
  v6:i64 = load.4u $1 align 4 tag 3
  v7:i32 = trunc v6
  v8:i32 = icmp.eq v7, 0
  brif v8, b2, b3
b2:
  v9:i64 = load.4u $0 align 4 tag 3
  v10:i32 = trunc v9
  v11:i64 = ext.4u v10
  ret v11
b3:
  v12:i64 = load.4u $1 align 4 tag 3
  v13:i32 = trunc v12
  v14:i64 = ext.4u v13
  v15:i64 = load.4u $0 align 4 tag 3
  v16:i32 = trunc v15
  v17:i64 = load.4u $1 align 4 tag 3
  v18:i32 = trunc v17
  v19:i32 = urem v16, v18
  v20:i64 = ext.4u v19
  br b1(v14, v20)
}
```

## Notes

`return x + f(y)` works too, for integer additions, multiplications and bitwise operations: the sum so far travels in a parameter of its own. All such calls in a function have to use the same operation. So does `return f(x) + 1 + f(y)`, with up to four operations in a row.

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

It runs more than once, and each place in the pipeline has a name of its own: `tail-recursion` and `tail-recursion-again`. [The order of the passes](../passes.md#order) shows each of them in its place.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-tail-recursion,-tail-recursion-again`.

## Source

The pass is in [`src/vir/pass/tail-recursion.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/tail-recursion.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/tail-recursion`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/tail-recursion).
