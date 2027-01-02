# `lane-moves`

`lane-moves` makes one shuffle of a vector that's put together from another vector's elements.

## Example

```cpp
typedef unsigned short Words __attribute__((vector_size(16)));

Words up(Words v) {
  return Words{0, v[0], v[1], v[2], v[3], v[4], v[5], v[6]};
}
```

Compiled with `-O2`, the function looks like this in VIR before `lane-moves` runs:

```rust hl_lines="22-41"
func @_Z2upDv8_t %s0 {
  slot $0 size 16 align 16 hint 0
  slot $1 size 16 align 16 hint 80
b0:
  v0:i64x2 = param 0.0
  store.8 $0, v0 align 16
  store.2 $1, 0:i32 align 16
  v1:i32 = load.2u $0 align 2
  store.2 $1+2, v1 align 2
  v2:i32 = load.2u $0+2 align 2
  store.2 $1+4, v2 align 4
  v3:i32 = load.2u $0+4 align 2
  store.2 $1+6, v3 align 2
  v4:i32 = load.2u $0+6 align 2
  store.2 $1+8, v4 align 8
  v5:i32 = load.2u $0+8 align 2
  store.2 $1+10, v5 align 2
  v6:i32 = load.2u $0+10 align 2
  store.2 $1+12, v6 align 4
  v7:i32 = load.2u $0+12 align 2
  store.2 $1+14, v7 align 2
  v8:i32 = and 0, 65535
  v9:i32 = and v1, 65535
  v10:i32 = shl v9, 16
  v11:i32 = or v8, v10
  v12:i32x4 = vsplat v11
  v13:i32 = and v2, 65535
  v14:i32 = and v3, 65535
  v15:i32 = shl v14, 16
  v16:i32 = or v13, v15
  v17:i32x4 = vinsert v12, v16, 1
  v18:i32 = and v4, 65535
  v19:i32 = and v5, 65535
  v20:i32 = shl v19, 16
  v21:i32 = or v18, v20
  v22:i32x4 = vinsert v17, v21, 2
  v23:i32 = and v6, 65535
  v24:i32 = and v7, 65535
  v25:i32 = shl v24, 16
  v26:i32 = or v23, v25
  v27:i32x4 = vinsert v22, v26, 3
  v28:i64x2 = bitcast v27
  ret v28
}
```

And after:

```rust hl_lines="22-23"
func @_Z2upDv8_t %s0 {
  slot $0 size 16 align 16 hint 0
  slot $1 size 16 align 16 hint 80
b0:
  v0:i64x2 = param 0.0
  store.8 $0, v0 align 16
  store.2 $1, 0:i32 align 16
  v1:i32 = load.2u $0 align 2
  store.2 $1+2, v1 align 2
  v2:i32 = load.2u $0+2 align 2
  store.2 $1+4, v2 align 4
  v3:i32 = load.2u $0+4 align 2
  store.2 $1+6, v3 align 2
  v4:i32 = load.2u $0+6 align 2
  store.2 $1+8, v4 align 8
  v5:i32 = load.2u $0+8 align 2
  store.2 $1+10, v5 align 2
  v6:i32 = load.2u $0+10 align 2
  store.2 $1+12, v6 align 4
  v7:i32 = load.2u $0+12 align 2
  store.2 $1+14, v7 align 2
  v8:i64x2 = vshuffle v0, v0, 32, 32, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13
  v9:i32x4 = bitcast v8
  v10:i64x2 = bitcast v9
  ret v10
}
```

## Notes

It runs for x86-64 and arm64, and for WebAssembly with `-msimd128`. On x86-64 it makes only the shuffles that one or two instructions do. On arm64 and WebAssembly, it makes any.

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for x86-64, arm64, and WebAssembly with `-msimd128`.

It runs more than once, and each place in the pipeline has a name of its own: `lane-moves`, `lane-moves-late`, and `lane-moves-joined`. [The order of the passes](../passes.md#order) shows each of them in its place.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-lane-moves,-lane-moves-late,-lane-moves-joined`.

## Source

The pass is in [`src/vir/pass/lane-moves.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/lane-moves.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/lane-moves`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/lane-moves).
