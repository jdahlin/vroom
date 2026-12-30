# `wasm-operators`

`wasm-operators` simplifies WebAssembly's own vector instructions.

## Example

```cpp
typedef int Ints __attribute__((vector_size(16)));

Ints clear(Ints a, Ints b) {
  return a & ~b;
}
```

Compiled with `-O2 --target=wasm32-unknown-emscripten -msimd128 -ffreestanding`, the function looks like this in VIR before `wasm-operators` runs:

```rust hl_lines="5-6"
func @_Z5clearDv4_iS_ %s0 {
b0:
  v0:i64x2 = param 0.0
  v1:i64x2 = param 1.0
  v2:i64x2 = wasm v1, v1, 216
  v3:i64x2 = and v0, v2
  ret v3
}
```

And after:

```rust hl_lines="5"
func @_Z5clearDv4_iS_ %s0 {
b0:
  v0:i64x2 = param 0.0
  v1:i64x2 = param 1.0
  v2:i64x2 = wasm v0, v1, 218
  ret v2
}
```

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for WebAssembly with `-msimd128`.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-wasm-operators`.

## Source

The pass is in [`src/arch/wasm/vir/operators.cpp`](https://github.com/jdahlin/vroom/blob/main/src/arch/wasm/vir/operators.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp).
