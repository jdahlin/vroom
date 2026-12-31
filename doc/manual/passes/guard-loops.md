# `guard-loops`

`guard-loops` makes a loop's first test in front of the loop as well. Behind it, the loop is known to run at least once, so its loads and stores can move out.

## Example

```cpp
int state;

void run(int n) {
  for (int i = 0; i < n; i++)
    state = state * 3 + 1;
}
```

Compiled with `-O2`, the function looks like this in VIR before `guard-loops` runs:

```rust
func @_Z3runi %s0 {
b0:
  v0:i64 = param 0.0
  v1:i32 = trunc v0
  v2:ptr = ptradd @state, 0
  br b1(0)
b1(v3:i32):
  v4:i32 = icmp.slt v3, v1
  brif v4, b2, b3
b2:
  v5:i32 = load.4u v2 align 4 tag 3
  v6:i32 = mul v5, 3 nsw
  v7:i32 = add v6, 1 nsw
  store.4 v2, v7 align 4 tag 3
  v8:i32 = add v3, 1 nsw
  br b1(v8) finite
b3:
  ret
}
```

And after:

```rust hl_lines="6-8 21-24"
func @_Z3runi %s0 {
b0:
  v0:i64 = param 0.0
  v1:i32 = trunc v0
  v2:ptr = ptradd @state, 0
  v3:i32 = icmp.sgt v1, 0
  brif v3, b1, b5
b1:
  br b2(0)
b2(v4:i32):
  v5:i32 = icmp.slt v4, v1
  brif v5, b3, b4
b3:
  v6:i32 = load.4u v2 align 4 tag 3
  v7:i32 = mul v6, 3 nsw
  v8:i32 = add v7, 1 nsw
  store.4 v2, v8 align 4 tag 3
  v9:i32 = add v4, 1 nsw
  br b2(v9) finite
b4:
  br b6
b5:
  br b6
b6:
  ret
}
```

## Notes

`-fno-rotate-loops` turns it off.

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

To turn it off, use [`-fno-rotate-loops`](../options/other-optimizations.md).

## Source

The pass is in [`src/vir/pass/rotate-loops.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/rotate-loops.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/guard-loops`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/guard-loops).
