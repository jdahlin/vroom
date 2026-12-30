# `unroll-two`

`unroll-two` runs a small vector loop's body twice each round when the number of rounds is even and known. The counter and the branch then cost half as much.

## Example

```cpp
typedef int Ints __attribute__((vector_size(16)));

void add(Ints *__restrict to, const Ints *__restrict a, const Ints *__restrict b) {
  for (unsigned i = 0; i < 192; i++)
    to[i] = a[i] + b[i];
}
```

Compiled with `-O2`, the function looks like this in VIR before `unroll-two` runs:

```rust
func @_Z3addPDv4_iPKS_S2_ %s0 {
b0:
  v0:ptr = param 0.0
  v1:ptr = param 1.0
  v2:ptr = param 2.0
  br b1(0)
b1(v3:i64):
  v4:i32 = icmp.ult v3, 3072
  brif v4, b2, b3
b2:
  v5:ptr = ptradd v1, v3
  v6:i64x2 = load.8 v5 align 16
  v7:ptr = ptradd v2, v3
  v8:i64x2 = load.8 v7 align 16
  v9:i32x4 = bitcast v6
  v10:i32x4 = bitcast v8
  v11:i32x4 = add v9, v10
  v12:ptr = ptradd v0, v3
  v13:i64x2 = bitcast v11
  store.8 v12, v13 align 16
  v14:i64 = add v3, 16
  br b1(v14) finite
b3:
  ret
}
```

And after:

```rust hl_lines="22-32"
func @_Z3addPDv4_iPKS_S2_ %s0 {
b0:
  v0:ptr = param 0.0
  v1:ptr = param 1.0
  v2:ptr = param 2.0
  br b1(0)
b1(v3:i64):
  v4:i32 = icmp.ult v3, 3072
  brif v4, b2, b3
b2:
  v5:ptr = ptradd v1, v3
  v6:i64x2 = load.8 v5 align 16
  v7:ptr = ptradd v2, v3
  v8:i64x2 = load.8 v7 align 16
  v9:i32x4 = bitcast v6
  v10:i32x4 = bitcast v8
  v11:i32x4 = add v9, v10
  v12:ptr = ptradd v0, v3
  v13:i64x2 = bitcast v11
  store.8 v12, v13 align 16
  v14:i64 = add v3, 16
  v15:ptr = ptradd v1, v14
  v16:i64x2 = load.8 v15 align 16
  v17:ptr = ptradd v2, v14
  v18:i64x2 = load.8 v17 align 16
  v19:i32x4 = bitcast v16
  v20:i32x4 = bitcast v18
  v21:i32x4 = add v19, v20
  v22:ptr = ptradd v0, v14
  v23:i64x2 = bitcast v21
  store.8 v22, v23 align 16
  v24:i64 = add v3, 32
  br b1(v24) finite
b3:
  ret
}
```

## When it runs

It runs from `-O2`: at `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-unroll-two`.

## Source

The pass is in [`src/vir/pass/unroll-two.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/unroll-two.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/unroll-two`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/unroll-two).
