# `copied-fields`

`copied-fields` loads and stores the fields of a small struct one by one, in a loop that copies the whole struct at once. The vectorizer can then see the numbers.

## Example

```cpp
struct Pair { int a, b; };

void turn(Pair *to, const Pair *from, int n) {
  for (int i = 0; i < n; i++) {
    const Pair p = from[i];
    to[i] = {p.a - p.b, p.a ^ p.b};
  }
}
```

Compiled with `-O2`, the function looks like this in VIR before `copied-fields` runs:

```rust hl_lines="15-18 22-26"
func @_Z4turnP4PairPKS_i %s0 {
b0:
  v0:ptr = param 0.0
  v1:ptr = param 1.0
  v2:i64 = param 2.0
  v3:i32 = trunc v2
  br b1(0)
b1(v4:i32):
  v5:i64 = ext.4s v4
  v6:i32 = icmp.slt v4, v3
  brif v6, b2, b3
b2:
  v7:i64 = mul v5, 8 nsw
  v8:ptr = ptradd v1, v7
  v9:i64 = load.8u v8 align 4
  v10:i32 = trunc v9
  v11:i64 = lshr v9, 32
  v12:i32 = trunc v11
  v13:i32 = sub v10, v12 nsw
  v14:i32 = xor v10, v12
  v15:ptr = ptradd v0, v7
  v16:i64 = ext.4u v13
  v17:i64 = ext.4u v14
  v18:i64 = shl v17, 32
  v19:i64 = or v16, v18
  store.8 v15, v19 align 4
  v20:i32 = add v4, 1 nsw
  br b1(v20) finite
b3:
  ret
}
```

And after:

```rust hl_lines="15-17 21-23"
func @_Z4turnP4PairPKS_i %s0 {
b0:
  v0:ptr = param 0.0
  v1:ptr = param 1.0
  v2:i64 = param 2.0
  v3:i32 = trunc v2
  br b1(0)
b1(v4:i32):
  v5:i64 = ext.4s v4
  v6:i32 = icmp.slt v4, v3
  brif v6, b2, b3
b2:
  v7:i64 = mul v5, 8 nsw
  v8:ptr = ptradd v1, v7
  v9:i32 = load.4u v8 align 4
  v10:ptr = ptradd v8, 4
  v11:i32 = load.4u v10 align 4
  v12:i32 = sub v9, v11 nsw
  v13:i32 = xor v9, v11
  v14:ptr = ptradd v0, v7
  store.4 v14, v12 align 4
  v15:ptr = ptradd v14, 4
  store.4 v15, v13 align 4
  v16:i32 = add v4, 1 nsw
  br b1(v16) finite
b3:
  ret
}
```

## Notes

The struct has to have two fields of 4 bytes.

## When it runs

It runs from `-O2`: at `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-copied-fields`.

## Source

The pass is in [`src/vir/pass/copied-fields.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/copied-fields.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/copied-fields`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/copied-fields).
