# `promote`

`promote` keeps a local variable in registers instead of in memory. It takes each frame slot whose address goes nowhere else, and replaces its loads and stores with values. Most other passes see little until this one has run.

## Example

```cpp
int pick(int a, int b, bool second) {
  int r = a;
  if (second)
    r = b;
  return r + 1;
}
```

Compiled with `-O2`, the function looks like this in VIR before `promote` runs:

```rust hl_lines="2-5 11 13 16-17 19-20 24 26-29"
func @_Z4pickiib %s0 {
  slot $0 size 4 align 4
  slot $1 size 4 align 4
  slot $2 size 1 align 1
  slot $3 size 4 align 4
b0:
  v0:i64 = param 0.0
  v1:i64 = param 1.0
  v2:i64 = param 2.0 byte
  v3:i32 = trunc v0
  store.4 $0, v3 align 4
  v4:i32 = trunc v1
  store.4 $1, v4 align 4
  v5:i32 = trunc v2
  v6:i32 = ext.1u v5
  store.1 $2, v6
  v7:i64 = load.4s $0 align 4 tag 3
  v8:i32 = trunc v7
  store.4 $3, v8 align 4 tag 3
  v9:i64 = load.1u $2 tag 1 bits 1
  v10:i32 = trunc v9
  brif v10, b1, b2
b1:
  v11:i64 = load.4s $1 align 4 tag 3
  v12:i32 = trunc v11
  store.4 $3, v12 align 4 tag 3
  br b2
b2:
  v13:i64 = load.4s $3 align 4 tag 3
  v14:i32 = trunc v13
  v15:i32 = add v14, 1 nsw
  v16:i64 = ext.4u v15
  ret v16
}
```

And after:

```rust hl_lines="10 12 16-18 20-22"
func @_Z4pickiib %s0 {
b0:
  v0:i64 = param 0.0
  v1:i64 = param 1.0
  v2:i64 = param 2.0 byte
  v3:i32 = trunc v0
  v4:i32 = trunc v1
  v5:i32 = trunc v2
  v6:i32 = ext.1u v5
  v7:i64 = ext.4s v3
  v8:i32 = trunc v7
  v9:i64 = ext.1u v6
  v10:i32 = trunc v9
  brif v10, b2, b1
b1:
  br b3(v8)
b2:
  v11:i64 = ext.4s v4
  v12:i32 = trunc v11
  br b3(v12)
b3(v13:i32):
  v14:i64 = ext.4s v13
  v15:i32 = trunc v14
  v16:i32 = add v15, 1 nsw
  v17:i64 = ext.4u v16
  ret v17
}
```

## Notes

A slot whose address goes to a call, or is stored somewhere, stays in memory. So does a `volatile` variable.

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

It runs more than once, and each place in the pipeline has a name of its own: `promote`, `promote-simplified`, `promote-again`, `promote-answered`, and `promote-sunk`. [The order of the passes](../passes.md#order) shows each of them in its place.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-promote,-promote-simplified,-promote-again,-promote-answered,-promote-sunk`.

## Source

The pass is in [`src/vir/pass/slot-promotion.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/slot-promotion.cpp) and [`src/vir/pass/slot-promotion/`](https://github.com/jdahlin/vroom/tree/main/src/vir/pass/slot-promotion), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/promote`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/promote).
