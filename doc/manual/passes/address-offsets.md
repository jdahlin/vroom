# `address-offsets`

`address-offsets` takes the constant out of an index and adds it to the address instead, where it costs nothing. In `p[i + 1]`, the `+ 1` disappears into the instruction.

## Example

```cpp
long sum(const long *p, long i) {
  return p[i] + p[i + 1] + p[i + 2];
}
```

Compiled with `-O2`, the function looks like this in VIR before `address-offsets` runs:

```rust hl_lines="9 13"
func @_Z3sumPKll %s0 {
b0:
  v0:ptr = param 0.0
  v1:i64 = param 1.0
  v2:i64 = mul v1, 8 nsw
  v3:ptr = ptradd v0, v2
  v4:i64 = load.8u v3 align 8 tag 4
  v5:i64 = mul v1, 8
  v6:i64 = add v5, 8
  v7:ptr = ptradd v0, v6
  v8:i64 = load.8u v7 align 8 tag 4
  v9:i64 = add v4, v8 nsw
  v10:i64 = add v5, 16
  v11:ptr = ptradd v0, v10
  v12:i64 = load.8u v11 align 8 tag 4
  v13:i64 = add v9, v12 nsw
  ret v13
}
```

And after:

```rust hl_lines="10 14"
func @_Z3sumPKll %s0 {
b0:
  v0:ptr = param 0.0
  v1:i64 = param 1.0
  v2:i64 = mul v1, 8 nsw
  v3:ptr = ptradd v0, v2
  v4:i64 = load.8u v3 align 8 tag 4
  v5:i64 = mul v1, 8
  v6:ptr = ptradd v0, v5
  v7:ptr = ptradd v6, 8
  v8:i64 = load.8u v7 align 8 tag 4
  v9:i64 = add v4, v8 nsw
  v10:ptr = ptradd v0, v5
  v11:ptr = ptradd v10, 16
  v12:i64 = load.8u v11 align 8 tag 4
  v13:i64 = add v9, v12 nsw
  ret v13
}
```

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for x86-64.

It runs more than once, and each place in the pipeline has a name of its own: `address-offsets` and `address-offsets-unrolled`. [The order of the passes](../passes.md#order) shows each of them in its place.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-address-offsets,-address-offsets-unrolled`.

## Source

The pass is in [`src/vir/pass/address-offsets.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/address-offsets.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/address-offsets`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/address-offsets).
