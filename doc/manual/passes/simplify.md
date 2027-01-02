# `simplify`

`simplify` is the pass that does the most. It applies algebraic rules, finds values that were already computed, forwards stores to loads, and removes code that nothing reads.

## Example

```cpp
unsigned mix(unsigned a, unsigned b) {
  unsigned x = (a + b) * 8;
  unsigned y = (b + a) * 8;
  return (x - y) + (a & 0xff & 0x0f) + (b ^ 0);
}
```

Compiled with `-O2`, the function looks like this in VIR before `simplify` runs:

```rust hl_lines="7-26 28-31"
func @_Z3mixjj %s0 {
b0:
  v0:i64 = param 0.0
  v1:i64 = param 1.0
  v2:i32 = trunc v0
  v3:i32 = trunc v1
  v4:i64 = ext.4u v2
  v5:i32 = trunc v4
  v6:i64 = ext.4u v3
  v7:i32 = trunc v6
  v8:i32 = add v5, v7
  v9:i32 = mul v8, 8
  v10:i64 = ext.4u v3
  v11:i32 = trunc v10
  v12:i64 = ext.4u v2
  v13:i32 = trunc v12
  v14:i32 = add v11, v13
  v15:i32 = mul v14, 8
  v16:i64 = ext.4u v9
  v17:i32 = trunc v16
  v18:i64 = ext.4u v15
  v19:i32 = trunc v18
  v20:i32 = sub v17, v19
  v21:i64 = ext.4u v2
  v22:i32 = trunc v21
  v23:i32 = and v22, 255
  v24:i32 = and v23, 15
  v25:i32 = add v20, v24
  v26:i64 = ext.4u v3
  v27:i32 = trunc v26
  v28:i32 = xor v27, 0
  v29:i32 = add v25, v28
  v30:i64 = ext.4u v29
  ret v30
}
```

And after:

```rust
func @_Z3mixjj %s0 {
b0:
  v0:i64 = param 0.0
  v1:i64 = param 1.0
  v2:i32 = trunc v0
  v3:i32 = trunc v1
  v4:i32 = and v2, 15
  v5:i32 = add v4, v3
  v6:i64 = ext.4u v5
  ret v6
}
```

## Notes

It runs again after each pass that's likely to leave it something to do. LLVM's InstCombine, GVN, and EarlyCSE cover similar ground.

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

It runs more than once, and each place in the pipeline has a name of its own: `simplify-peeled`, `simplify`, `simplify-branches`, `simplify-again`, `simplify-answered`, `simplify-emptied`, `simplify-narrowed`, `simplify-unrolled`, `simplify-folded`, `simplify-vectorized`, `simplify-left`, `simplify-moved`, `simplify-factored`, `simplify-sunk`, `simplify-steady`, `simplify-hoisted`, and `simplify-counted`. [The order of the passes](../passes.md#order) shows each of them in its place.

No ordinary option turns it off. To see what it does for your program, leave it out at one or more of these places: `-fvir-passes=-simplify-peeled` leaves out one, and commas separate several.

## Source

The pass is in [`src/vir/pass/simplify.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/simplify.cpp) and [`src/vir/pass/simplify/`](https://github.com/jdahlin/vroom/tree/main/src/vir/pass/simplify), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/simplify`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/simplify).
