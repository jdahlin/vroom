# `place-blocks`

`place-blocks` places a block where it runs when an earlier pass has left it behind all others.

## Example

```cpp
unsigned run(unsigned x, int n) {
  static void *const code[] = {&&add, &&mix};
  unsigned y = 3;
  if (x & 4)
    goto mix;
  goto *code[x & 1];
add:
  x += 7 * y;
  goto *code[x & 1];
mix:
  y ^= x;
  if (--n)
    goto *code[y & 1];
  return x ^ y;
}
```

The jump to `mix` and the one through the table both enter the code of `mix`, so an earlier pass has put `mix`, and a block that only jumps to it, where neither runs in order. Compiled with `-O2`, the function looks like this in VIR before `place-blocks` runs:

```rust
func @_Z3runji %s0 {
  slot $0 size 4 align 4
  slot $1 size 4 align 4
  slot $2 size 4 align 4
b0:
  v0:i64 = param 0.0
  v1:i64 = param 1.0
  v2:i32 = trunc v0
  store.4 $0, v0 align 4
  store.4 $1, v1 align 4
  store.4 $2, 3:i32 align 4 tag 3
  v3:i32 = and v2, 4
  v4:i32 = icmp.ne v3, 0
  brif v4, b1, b2
b1:
  br b5
b2:
  v5:i32 = and v2, 1
  v6:i64 = ext.4u v5
  v7:i64 = mul v6, 8 nsw
  v8:ptr = ptradd @_ZZ3runjiE4code, v7
  v9:ptr = load.8 v8 align 8 tag 9
  br b3(v9, 3)
b3(v10:ptr, v11:i32):
  ibr v10 [b4, b5]
b4 addr:
  v12:i32 = shl v11, 3
  v13:i32 = sub v12, v11
  v14:i32 = load.4u $0 align 4 tag 3
  v15:i32 = add v13, v14
  store.4 $0, v15 align 4 tag 3
  v16:i32 = and v15, 1
  v17:i64 = ext.4u v16
  v18:i64 = mul v17, 8 nsw
  v19:ptr = ptradd @_ZZ3runjiE4code, v18
  v20:ptr = load.8 v19 align 8 tag 9
  br b3(v20, v11)
b5 addr:
  v21:i32 = load.4u $2 align 4 tag 3
  v22:i32 = load.4u $0 align 4 tag 3
  v23:i32 = xor v21, v22
  store.4 $2, v23 align 4 tag 3
  v24:i32 = load.4u $1 align 4 tag 3
  v25:i32 = sub v24, 1 nsw
  v26:i32 = icmp.ne v25, 0
  store.4 $1, v25 align 4 tag 3
  brif v26, b6, b7
b6:
  v27:i32 = and v23, 1
  v28:i64 = ext.4u v27
  v29:i64 = mul v28, 8 nsw
  v30:ptr = ptradd @_ZZ3runjiE4code, v29
  v31:ptr = load.8 v30 align 8 tag 9
  br b3(v31, v23)
b7:
  v32:i64 = ext.4u v21
  ret v32
}
```

And after:

```rust
func @_Z3runji %s0 {
  slot $0 size 4 align 4
  slot $1 size 4 align 4
  slot $2 size 4 align 4
b0:
  v0:i64 = param 0.0
  v1:i64 = param 1.0
  v2:i32 = trunc v0
  store.4 $0, v0 align 4
  store.4 $1, v1 align 4
  store.4 $2, 3:i32 align 4 tag 3
  v3:i32 = and v2, 4
  v4:i32 = icmp.ne v3, 0
  brif v4, b2, b1
b1:
  v5:i32 = and v2, 1
  v6:i64 = ext.4u v5
  v7:i64 = mul v6, 8 nsw
  v8:ptr = ptradd @_ZZ3runjiE4code, v7
  v9:ptr = load.8 v8 align 8 tag 9
  br b5(v9, 3)
b2:
  br b3
b3 addr:
  v10:i32 = load.4u $2 align 4 tag 3
  v11:i32 = load.4u $0 align 4 tag 3
  v12:i32 = xor v10, v11
  store.4 $2, v12 align 4 tag 3
  v13:i32 = load.4u $1 align 4 tag 3
  v14:i32 = sub v13, 1 nsw
  v15:i32 = icmp.ne v14, 0
  store.4 $1, v14 align 4 tag 3
  brif v15, b4, b7
b4:
  v16:i32 = and v12, 1
  v17:i64 = ext.4u v16
  v18:i64 = mul v17, 8 nsw
  v19:ptr = ptradd @_ZZ3runjiE4code, v18
  v20:ptr = load.8 v19 align 8 tag 9
  br b5(v20, v12)
b5(v21:ptr, v22:i32):
  ibr v21 [b6, b3]
b6 addr:
  v23:i32 = shl v22, 3
  v24:i32 = sub v23, v22
  v25:i32 = load.4u $0 align 4 tag 3
  v26:i32 = add v24, v25
  store.4 $0, v26 align 4 tag 3
  v27:i32 = and v26, 1
  v28:i64 = ext.4u v27
  v29:i64 = mul v28, 8 nsw
  v30:ptr = ptradd @_ZZ3runjiE4code, v29
  v31:ptr = load.8 v30 align 8 tag 9
  br b5(v31, v22)
b7:
  v32:i64 = ext.4u v10
  ret v32
}
```

## Notes

Only the order of the blocks changes. It matters because the next step, which chooses the registers, goes through the blocks in order and takes a jump backward for a loop. Values then seem to be needed for longer than they're, and the function saves registers that it has no use for.

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-place-blocks`.

## Source

The pass is in [`src/vir/pass/place-blocks.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/place-blocks.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/place-blocks`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/place-blocks).
