# `merge-blocks`

`merge-blocks` makes one block of several that do the same thing and end the same way. Library checks that are inlined many times leave such copies of their error message.

## Example

```cpp
void fail(const char *);

int get(const int *p, unsigned n, unsigned i, unsigned j) {
  if (i >= n) {
    fail("out of range");
    __builtin_trap();
  }
  if (j >= n) {
    fail("out of range");
    __builtin_trap();
  }
  return p[i] + p[j];
}
```

Compiled with `-O2`, the function looks like this in VIR before `merge-blocks` runs:

```rust hl_lines="11-13"
func @_Z3getPKijjj %s0 {
b0:
  v0:ptr = param 0.0
  v1:i64 = param 1.0
  v2:i64 = param 2.0
  v3:i64 = param 3.0
  v4:i32 = trunc v1
  v5:i32 = trunc v2
  v6:i32 = icmp.uge v5, v4
  brif v6, b1, b2
b1 cold:
  call @_Z4failPKc %s1 (@.L.str.1:ptr)
  trap
b2:
  v7:i32 = trunc v3
  v8:i32 = icmp.uge v7, v4
  brif v8, b3, b4
b3 cold:
  call @_Z4failPKc %s1 (@.L.str.1:ptr)
  trap
b4:
  v9:i64 = ext.4u v5
  v10:i64 = ext.4u v7
  v11:i64 = mul v9, 4 nsw
  v12:ptr = ptradd v0, v11
  v13:i32 = load.4u v12 align 4 tag 3
  v14:i64 = mul v10, 4 nsw
  v15:ptr = ptradd v0, v14
  v16:i32 = load.4u v15 align 4 tag 3
  v17:i32 = add v13, v16 nsw
  v18:i64 = ext.4u v17
  ret v18
}
```

And after:

```rust
func @_Z3getPKijjj %s0 {
b0:
  v0:ptr = param 0.0
  v1:i64 = param 1.0
  v2:i64 = param 2.0
  v3:i64 = param 3.0
  v4:i32 = trunc v1
  v5:i32 = trunc v2
  v6:i32 = icmp.uge v5, v4
  brif v6, b2, b1
b1:
  v7:i32 = trunc v3
  v8:i32 = icmp.uge v7, v4
  brif v8, b2, b3
b2 cold:
  call @_Z4failPKc %s1 (@.L.str.1:ptr)
  trap
b3:
  v9:i64 = ext.4u v5
  v10:i64 = ext.4u v7
  v11:i64 = mul v9, 4 nsw
  v12:ptr = ptradd v0, v11
  v13:i32 = load.4u v12 align 4 tag 3
  v14:i64 = mul v10, 4 nsw
  v15:ptr = ptradd v0, v14
  v16:i32 = load.4u v15 align 4 tag 3
  v17:i32 = add v13, v16 nsw
  v18:i64 = ext.4u v17
  ret v18
}
```

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-merge-blocks`.

## Source

The pass is in [`src/vir/pass/merge-blocks.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/merge-blocks.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/merge-blocks`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/merge-blocks).
