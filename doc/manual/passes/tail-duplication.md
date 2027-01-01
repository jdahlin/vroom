# `tail-duplication`

`tail-duplication` copies a short block that several paths share to the end of each path. It does this for the end of a loop and for a block that ends in a computed `goto`.

## Example

This is a small interpreter. Each operation ends by jumping to the next one.

```c
long run(const unsigned short *code, long *stack) {
  static const void *const table[] = {&&jump_if, &&push, &&end};
  goto *table[*code & 255];
jump_if:
  if (*--stack)
    code += *code >> 8;
  code++;
  goto *table[*code & 255];
push:
  *stack++ = *code++ >> 8;
  goto *table[*code & 255];
end:
  return stack[-1];
}
```

Compiled with `-O2`, the function looks like this in VIR before `tail-duplication` runs. Both outcomes of the `if` go to `b6`, which finds the next operation:

```rust hl_lines="34 35"
func @run %s0 {
b0:
  v0:ptr = param 0.0
  v1:ptr = param 1.0
  v2:i32 = load.2u v0 align 2 tag 2
  v3:i32 = and v2, 255
  v4:i64 = ext.4u v3
  v5:i64 = mul v4, 8
  v6:ptr = ptradd @table.7, v5
  v7:ptr = load.8 v6 align 8 tag 9
  br b1(v0, v1, v7)
b1(v8:ptr, v9:ptr, v10:ptr):
  ibr v10 [b3, b2, b7]
b2 addr:
  v11:i32 = load.2u v8 align 2 tag 2
  v12:i32 = ashr v11, 8
  v13:i64 = ext.4s v12
  store.8 v9, v13 align 8 tag 4
  v14:ptr = ptradd v9, 8
  v15:ptr = ptradd v8, 2
  v16:i32 = load.2u v15 align 2 tag 2
  v17:ptr = ptradd v8, 2
  v18:i32 = and v16, 255
  v19:i64 = ext.4u v18
  v20:i64 = mul v19, 8
  v21:ptr = ptradd @table.7, v20
  v22:ptr = load.8 v21 align 8 tag 9
  br b1(v17, v14, v22)
b3 addr:
  v23:ptr = ptradd v9, -8
  v24:i64 = load.8u v23 align 8 tag 4
  v25:ptr = ptradd v9, -8
  brif v24, b5, b4
b4:
  br b6(v8)
b5:
  v26:i32 = load.2u v8 align 2 tag 2
  v27:i32 = ashr v26, 8
  v28:i64 = ext.4s v27
  v29:i64 = mul v28, 2
  v30:ptr = ptradd v8, v29
  br b6(v30)
b6(v31:ptr):
  v32:ptr = ptradd v31, 2
  v33:i32 = load.2u v32 align 2 tag 2
  v34:ptr = ptradd v31, 2
  v35:i32 = and v33, 255
  v36:i64 = ext.4u v35
  v37:i64 = mul v36, 8
  v38:ptr = ptradd @table.7, v37
  v39:ptr = load.8 v38 align 8 tag 9
  br b1(v34, v25, v39)
b7 addr:
  v40:ptr = ptradd v9, -8
  v41:i64 = load.8u v40 align 8 tag 4
  ret v41
}
```

And after. `b4` finds the next operation itself:

```rust hl_lines="34 35 36 37 38 39 40 41 42 43"
func @run %s0 {
b0:
  v0:ptr = param 0.0
  v1:ptr = param 1.0
  v2:i32 = load.2u v0 align 2 tag 2
  v3:i32 = and v2, 255
  v4:i64 = ext.4u v3
  v5:i64 = mul v4, 8
  v6:ptr = ptradd @table.7, v5
  v7:ptr = load.8 v6 align 8 tag 9
  br b1(v0, v1, v7)
b1(v8:ptr, v9:ptr, v10:ptr):
  ibr v10 [b3, b2, b7]
b2 addr:
  v11:i32 = load.2u v8 align 2 tag 2
  v12:i32 = ashr v11, 8
  v13:i64 = ext.4s v12
  store.8 v9, v13 align 8 tag 4
  v14:ptr = ptradd v9, 8
  v15:ptr = ptradd v8, 2
  v16:i32 = load.2u v15 align 2 tag 2
  v17:ptr = ptradd v8, 2
  v18:i32 = and v16, 255
  v19:i64 = ext.4u v18
  v20:i64 = mul v19, 8
  v21:ptr = ptradd @table.7, v20
  v22:ptr = load.8 v21 align 8 tag 9
  br b1(v17, v14, v22)
b3 addr:
  v23:ptr = ptradd v9, -8
  v24:i64 = load.8u v23 align 8 tag 4
  v25:ptr = ptradd v9, -8
  brif v24, b5, b4
b4:
  v26:ptr = ptradd v8, 2
  v27:i32 = load.2u v26 align 2 tag 2
  v28:ptr = ptradd v8, 2
  v29:i32 = and v27, 255
  v30:i64 = ext.4u v29
  v31:i64 = mul v30, 8
  v32:ptr = ptradd @table.7, v31
  v33:ptr = load.8 v32 align 8 tag 9
  br b1(v28, v25, v33)
b5:
  v34:i32 = load.2u v8 align 2 tag 2
  v35:i32 = ashr v34, 8
  v36:i64 = ext.4s v35
  v37:i64 = mul v36, 2
  v38:ptr = ptradd v8, v37
  br b6(v38)
b6(v39:ptr):
  v40:ptr = ptradd v39, 2
  v41:i32 = load.2u v40 align 2 tag 2
  v42:ptr = ptradd v39, 2
  v43:i32 = and v41, 255
  v44:i64 = ext.4u v43
  v45:i64 = mul v44, 8
  v46:ptr = ptradd @table.7, v45
  v47:ptr = load.8 v46 align 8 tag 9
  br b1(v42, v25, v47)
b7 addr:
  v48:ptr = ptradd v9, -8
  v49:i64 = load.8u v48 align 8 tag 4
  ret v49
}
```

## Notes

The processor guesses where a computed `goto` leads before it knows. In an interpreter the next operation often depends on how an `if` went. With one jump for both outcomes, the guess was wrong twice as often in some builds of CPython, depending only on where in memory the code stood.

The end of a loop is copied for another reason. When a loop has an `if`, the compiler puts the outcome that it thinks is rare behind the loop. That outcome then had to jump out of the loop and back in. With a copy of the loop's end, it goes straight to the next round. This helps when the guess was wrong:

```c
struct object { int count; };

void share(struct object **to, struct object **from, int n) {
  for (int i = n; --i >= 0;) {
    struct object *o = from[i];
    if (o->count >= 0)
      o->count++;
    else
      o = 0;
    *to++ = o;
  }
}
```

A block that ends in a computed `goto` is copied if it has at most 24 instructions and calls nothing. The end of a loop is copied if it has at most six instructions, and the whole loop at most 32. A path that the program seldom takes keeps the shared block.

## When it runs

It runs from `-O2`: at `-O2`, `-O3` and `-Ofast`. It doesn't run at `-Os` and `-Oz`, because the copies take space. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-tail-duplication`.

## Source

The pass is in [`src/vir/pass/tail-duplication.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/tail-duplication.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/tail-duplication`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/tail-duplication).
