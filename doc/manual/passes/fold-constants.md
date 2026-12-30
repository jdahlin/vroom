# `fold-constants`

`fold-constants` computes an instruction at compile time when all its operands are constants. It runs where the larger [`simplify`](simplify.md) doesn't.

## Example

```c
double scale(double x) {
  return -2.0 + x * (4.0 / 5000);
}
```

Compiled as C with `-O0`, the function looks like this in VIR before `fold-constants` runs:

```rust hl_lines="6 8-13"
func @scale %s0 {
  slot $0 size 8 align 8 hint -8 pinned
b0:
  v0:f64 = param 0.0
  store.8 $0, v0 align 8
  v1:f64 = fneg 0x1p+1
  v2:f64 = load.8 $0 align 8
  v3:i64 = ext.4s 5000:i64
  v4:i32 = trunc v3
  v5:f64 = s2f v4
  v6:f64 = fdiv 0x1p+2, v5
  v7:f64 = fmul v2, v6
  v8:f64 = fadd v1, v7
  br b1
b1:
  ret v8
}
```

And after:

```rust hl_lines="7-8"
func @scale %s0 {
  slot $0 size 8 align 8 hint -8 pinned
b0:
  v0:f64 = param 0.0
  store.8 $0, v0 align 8
  v1:f64 = load.8 $0 align 8
  v2:f64 = fmul v1, 0x1.a36e2eb1c432dp-11
  v3:f64 = fadd -0x1p+1, v2
  br b1
b1:
  ret v3
}
```

## Notes

In C++, most constants are already folded before this pass sees them.

## When it runs

It runs at `-O0`, `-O1` and `-Og`. From `-O2`, other passes do its work. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-fold-constants`.

## Source

The pass is in [`src/vir/pass/simplify.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/simplify.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/fold-constants`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/fold-constants).
