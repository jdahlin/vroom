# `scaled-indexes`

`scaled-indexes` scales an index inside each address that uses it. x86-64 can multiply an index by 2, 4 or 8 as part of a load or store.

## Example

```cpp
void copy(int *a, const int *b, long i) {
  a[i] = b[i];
}
```

Compiled with `-O2`, the function looks like this in VIR before `scaled-indexes` runs:

```rust
func @_Z4copyPiPKil %s0 {
b0:
  v0:ptr = param 0.0
  v1:ptr = param 1.0
  v2:i64 = param 2.0
  v3:i64 = mul v2, 4 nsw
  v4:ptr = ptradd v1, v3
  v5:i32 = load.4u v4 align 4 tag 3
  v6:ptr = ptradd v0, v3
  store.4 v6, v5 align 4 tag 3
  ret
}
```

And after:

```rust hl_lines="9"
func @_Z4copyPiPKil %s0 {
b0:
  v0:ptr = param 0.0
  v1:ptr = param 1.0
  v2:i64 = param 2.0
  v3:i64 = mul v2, 4 nsw
  v4:ptr = ptradd v1, v3
  v5:i32 = load.4u v4 align 4 tag 3
  v6:i64 = mul v2, 4 nsw
  v7:ptr = ptradd v0, v6
  store.4 v7, v5 align 4 tag 3
  ret
}
```

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for x86-64.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-scaled-indexes`.

## Source

The pass is in [`src/vir/pass/scaled-indexes.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/scaled-indexes.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/scaled-indexes`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/scaled-indexes).
