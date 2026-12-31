# `vector-elements`

`vector-elements` builds a vector from its elements in registers. Without it, the elements go to memory one by one, and the load of the whole vector has to wait for all of them.

## Example

```cpp
typedef short Shorts __attribute__((vector_size(16)));

int a, b;

Shorts pattern() {
  short c = a, d = b;
  return Shorts{c, d, c, c, d, c, c, d};
}
```

Compiled with `-O2`, the function looks like this in VIR before `vector-elements` runs:

```rust hl_lines="14"
func @_Z7patternv %s0 {
  slot $0 size 16 align 16 hint 0
b0:
  v0:i32 = load.4u @a align 4 tag 3
  v1:i32 = load.4u @b align 4 tag 3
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

```rust hl_lines="14-34"
func @_Z7patternv %s0 {
  slot $0 size 16 align 16 hint 0
b0:
  v0:i32 = load.4u @a align 4 tag 3
  v1:i32 = load.4u @b align 4 tag 3
  store.2 $0, v0 align 16
  store.2 $0+2, v1 align 2
  store.2 $0+4, v0 align 4
  store.2 $0+6, v0 align 2
  store.2 $0+8, v1 align 8
  store.2 $0+10, v0 align 2
  store.2 $0+12, v0 align 4
  store.2 $0+14, v1 align 2
  v2:i32 = and v0, 65535
  v3:i32 = and v1, 65535
  v4:i32 = shl v3, 16
  v5:i32 = or v2, v4
  v6:i32x4 = vsplat v5
  v7:i32 = and v0, 65535
  v8:i32 = and v0, 65535
  v9:i32 = shl v8, 16
  v10:i32 = or v7, v9
  v11:i32x4 = vinsert v6, v10, 1
  v12:i32 = and v1, 65535
  v13:i32 = and v0, 65535
  v14:i32 = shl v13, 16
  v15:i32 = or v12, v14
  v16:i32x4 = vinsert v11, v15, 2
  v17:i32 = and v0, 65535
  v18:i32 = and v1, 65535
  v19:i32 = shl v18, 16
  v20:i32 = or v17, v19
  v21:i32x4 = vinsert v16, v20, 3
  v22:i64x2 = bitcast v21
  ret v22
}
```

## When it runs

It runs from `-O2`: at `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-vector-elements`.

## Source

The pass is in [`src/vir/pass/vector-elements.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/vector-elements.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/vector-elements`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/vector-elements).
