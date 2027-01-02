# `hoist-loop-constants`

`hoist-loop-constants` computes a loop's constants once in front of it. Some constants cost an instruction each time: the address of a global, a floating-point number, or an integer too large to be part of an instruction.

## Example

```cpp
void add(float *a, int n) {
  for (int i = 0; i < n; i++)
    a[i] = a[i] * 3.5f;
}
```

Compiled with `-O1`, the function looks like this in VIR before `hoist-loop-constants` runs:

```rust hl_lines="15"
func @_Z3addPfi %s0 {
b0:
  v0:ptr = param 0.0
  v1:i64 = param 1.0
  v2:i32 = trunc v1
  br b1(0)
b1(v3:i32):
  v4:i32 = icmp.slt v3, v2
  brif v4, b2, b3
b2:
  v5:i64 = ext.4s v3
  v6:i64 = mul v5, 4 nsw
  v7:ptr = ptradd v0, v6
  v8:f32 = load.4 v7 align 4 tag 6
  v9:f32 = fmul v8, 0x1.cp+1
  store.4 v7, v9 align 4 tag 6
  v10:i32 = add v3, 1 nsw
  br b1(v10) finite
b3:
  ret
}
```

And after:

```rust hl_lines="6 16"
func @_Z3addPfi %s0 {
b0:
  v0:ptr = param 0.0
  v1:i64 = param 1.0
  v2:i32 = trunc v1
  v3:f32 = bitcast 1080033280
  br b1(0)
b1(v4:i32):
  v5:i32 = icmp.slt v4, v2
  brif v5, b2, b3
b2:
  v6:i64 = ext.4s v4
  v7:i64 = mul v6, 4 nsw
  v8:ptr = ptradd v0, v7
  v9:f32 = load.4 v8 align 4 tag 6
  v10:f32 = fmul v9, v3
  store.4 v8, v10 align 4 tag 6
  v11:i32 = add v4, 1 nsw
  br b1(v11) finite
b3:
  ret
}
```

## Notes

Each constant takes a register for the whole loop, so the pass hoists only a few: 12 on arm64 and 6 elsewhere. In a loop that calls functions, it hoists floating-point constants on arm64, at most 4, and nothing elsewhere, because a call can overwrite the registers.

On arm64, where the address of a symbol takes two instructions, an interpreter that jumps through a table of labels gets the table's address once, at the start of the function, if 8 blocks or more read it.

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

It runs more than once, and each place in the pipeline has a name of its own: `hoist-loop-constants` and `hoist-loop-constants-again`. [The order of the passes](../passes.md#order) shows each of them in its place.

To turn it off, use [`-fno-hoist-loop-constants`](../options/hoist-loop-constants.md).

## Source

The pass is in [`src/vir/pass/hoist-loop-constants.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/hoist-loop-constants.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/hoist-loop-constants`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/hoist-loop-constants).
