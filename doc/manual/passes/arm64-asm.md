# `arm64-asm`

`arm64-asm` turns an `asm` statement that's one vector instruction into that instruction. Most intrinsics of `<arm_neon.h>` are such statements.

The other passes can't look inside an `asm`. Once it's an instruction, they can move it out of a loop, compute it once where it was written twice, and unroll the loop it's in.

## Example

```cpp
#include <arm_neon.h>

int32x4_t add_products(int32x4_t sum, int16x4_t a, int16x4_t b) {
  return vmlal_s16(sum, a, b);
}
```

Compiled with `-O2` for arm64, the function looks like this in VIR before `arm64-asm` runs:

```rust hl_lines="6"
func @_Z12add_products11__Int32x4_t11__Int16x4_tS0_ %s0 {
b0:
  v0:i64x2 = param 0.0
  v1:f64 = param 1.0
  v2:f64 = param 2.0
  v3:i64x2 = asm !0 outs(282624) ins(17059840 v0, 282881 v1, 283138 v2)
  ret v3
}
```

And after:

```rust hl_lines="6"
func @_Z12add_products11__Int32x4_t11__Int16x4_tS0_ %s0 {
b0:
  v0:i64x2 = param 0.0
  v1:f64 = param 1.0
  v2:f64 = param 2.0
  v3:i64x2 = neoninto v0, v1, v2 form 7392
  ret v3
}
```

## Notes

The statement must have one output and up to three inputs. Each is a vector register (`w`) or a constant. The pass leaves a statement alone if it's `volatile`, has clobbers, or names a register itself.

It also leaves every statement alone in a function that reads or changes the rounding mode.

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It only works for arm64.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-arm64-asm`.

## Source

The pass is in [`src/arch/a64/vir/assembly-instructions.cpp`](https://github.com/jdahlin/vroom/blob/main/src/arch/a64/vir/assembly-instructions.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp).
