# `unread-stores`

`unread-stores` removes a store to a frame slot when no path from it reads those bytes before the function ends or writes them again. [`dead-stores`](dead-stores.md) asks whether anything in the whole function reads them.

## Example

```c
typedef short shorts __attribute__((vector_size(16)));

int a, b;

shorts pattern(void) {
  short c = a, d = b;
  shorts v = {c, d, c, c, d, c, c, d};
  return v;
}
```

Compiled as C with `-O1`, the function looks like this in VIR before `unread-stores` runs:

```rust hl_lines="6"
func @pattern %s0 {
  slot $0 size 16 align 16 hint 224
b0:
  v0:i64 = load.4s @a align 4 tag 3
  v1:i64 = load.4s @b align 4 tag 3
  memset $0, 0, 16
  store.2 $0, v0 align 16
  store.2 $0+2, v1 align 2
  store.2 $0+4, v0 align 4
  store.2 $0+6, v0 align 2
  store.2 $0+8, v1 align 8
  store.2 $0+10, v0 align 2
  store.2 $0+12, v0 align 4
  store.2 $0+14, v1 align 2
  v2:i64x2 = load.8 $0 align 16
  ret v2
}
```

And after:

```rust
func @pattern %s0 {
  slot $0 size 16 align 16 hint 224
b0:
  v0:i64 = load.4s @a align 4 tag 3
  v1:i64 = load.4s @b align 4 tag 3
  store.2 $0, v0 align 16
  store.2 $0+2, v1 align 2
  store.2 $0+4, v0 align 4
  store.2 $0+6, v0 align 2
  store.2 $0+8, v1 align 8
  store.2 $0+10, v0 align 2
  store.2 $0+12, v0 align 4
  store.2 $0+14, v1 align 2
  v2:i64x2 = load.8 $0 align 16
  ret v2
}
```

## Notes

It looks at slots of at most 64 bytes.

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-unread-stores`.

## Source

The pass is in [`src/vir/pass/unread-stores.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/unread-stores.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/unread-stores`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/unread-stores).
