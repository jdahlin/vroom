# `merge-stores`

`merge-stores` makes one store of several constants, or copies of one value, that go side by side in memory.

## Example

```cpp
struct Header { short kind, flags; int length; };

void start(Header *h) {
  h->kind = 1;
  h->flags = 2;
  h->length = 3;
}
```

Compiled with `-O2`, the function looks like this in VIR before `merge-stores` runs:

```rust hl_lines="4 6 8"
func @_Z5startP6Header %s0 {
b0:
  v0:ptr = param 0.0
  store.2 v0, 1:i32 align 4 tag 2
  v1:ptr = ptradd v0, 2
  store.2 v1, 2:i32 align 2 tag 2
  v2:ptr = ptradd v0, 4
  store.4 v2, 3:i32 align 4 tag 3
  ret
}
```

And after:

```rust hl_lines="6"
func @_Z5startP6Header %s0 {
b0:
  v0:ptr = param 0.0
  v1:ptr = ptradd v0, 2
  v2:ptr = ptradd v0, 4
  store.8 v0, 12885032961:i64 align 4
  ret
}
```

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-merge-stores`.

## Source

The pass is in [`src/vir/pass/merge-stores.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/merge-stores.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/merge-stores`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/merge-stores).
