# `wide-logic`

`wide-logic` joins bytes that go side by side with others, 4, 8 or 16 at once.

## Example

```cpp
void fill(unsigned char *);

void key_add(const unsigned char *key) {
  unsigned char state[4];
  fill(state);
  for (int i = 0; i < 4; i++)
    state[i] ^= key[i];
  fill(state);
}
```

Compiled with `-O2`, the function looks like this in VIR before `wide-logic` runs:

```rust hl_lines="6-7 9-24"
func @_Z7key_addPKh %s0 {
  slot $0 size 4 align 1 hint 0
b0:
  v0:ptr = param 0.0
  call @_Z4fillPh %s0 ($0:ptr)
  v1:i32 = load.1u v0
  v2:i32 = load.1u $0
  v3:i32 = xor v2, v1
  store.1 $0, v3
  v4:ptr = ptradd v0, 1
  v5:i32 = load.1u v4
  v6:i32 = load.1u $0+1
  v7:i32 = xor v6, v5
  store.1 $0+1, v7
  v8:ptr = ptradd v0, 2
  v9:i32 = load.1u v8
  v10:i32 = load.1u $0+2
  v11:i32 = xor v10, v9
  store.1 $0+2, v11
  v12:ptr = ptradd v0, 3
  v13:i32 = load.1u v12
  v14:i32 = load.1u $0+3
  v15:i32 = xor v14, v13
  store.1 $0+3, v15
  call @_Z4fillPh %s0 ($0:ptr)
  ret
}
```

And after:

```rust hl_lines="6-7 9"
func @_Z7key_addPKh %s0 {
  slot $0 size 4 align 1 hint 0
b0:
  v0:ptr = param 0.0
  call @_Z4fillPh %s0 ($0:ptr)
  v1:i32 = load.4u $0
  v2:i32 = load.4u v0
  v3:i32 = xor v1, v2
  store.4 $0, v3
  call @_Z4fillPh %s0 ($0:ptr)
  ret
}
```

## Notes

It works for `&`, `|` and `^`, on bytes and on numbers of two bytes. One side can also be constants. If the two sides might overlap in memory, the bytes are joined one at a time.

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-wide-logic`.

## Source

The pass is in [`src/vir/pass/wide-logic.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/wide-logic.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/wide-logic`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/wide-logic).
