# `aggregate-copy`

`aggregate-copy` avoids copying a struct through a temporary. It writes the fields straight to where the copy would have put them.

## Example

```c
struct box { int a, b; long rest[12]; };

struct box make(int x) {
  struct box t = {x, 1, {0}};
  struct box r = t;
  return r;
}
```

Compiled as C with `-O2`, the function looks like this in VIR before `aggregate-copy` runs:

```rust hl_lines="2-3 7-11"
func @make %s0 {
  slot $0 size 104 align 8 hint 272
  slot $1 size 104 align 8 hint 104
b0:
  v0:ptr = param 0xffff.0
  v1:i64 = param 0.0
  memset $0, 0, 104
  store.4 $0, v1 align 8
  store.4 $0+4, 1:i32 align 4
  memcpy $1, $0, 104
  memcpy v0, $1, 104
  ret
}
```

And after:

```rust hl_lines="5-8"
func @make %s0 {
b0:
  v0:ptr = param 0xffff.0
  v1:i64 = param 0.0
  memset v0, 0, 104
  store.4 v0, v1 align 8
  v2:ptr = ptradd v0, 4
  store.4 v2, 1:i32 align 4
  ret
}
```

## When it runs

It runs from `-O2`: at `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-aggregate-copy`.

## Source

The pass is in [`src/vir/pass/aggregate-copy.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/aggregate-copy.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/aggregate-copy`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/aggregate-copy).
