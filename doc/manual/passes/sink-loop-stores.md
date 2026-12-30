# `sink-loop-stores`

`sink-loop-stores` keeps a variable in a register while a loop runs, and stores it once when the loop ends.

## Example

```cpp
int state;

void run(int n) {
  for (int i = 0; i < n; i++)
    state = state * 3 + 1;
}
```

Compiled with `-O2`, the function looks like this in VIR before `sink-loop-stores` runs:

```rust hl_lines="14 17 21-22"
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

And after:

```rust hl_lines="2 10-13 19 22 26-27"
func @_Z3runi %s0 {
  slot $0 size 4 align 4
b0:
  v0:i64 = param 0.0
  v1:i32 = trunc v0
  v2:ptr = ptradd @state, 0
  v3:i32 = icmp.sgt v1, 0
  brif v3, b2, b1
b1:
  br b6
b2:
  v4:i32 = load.4u @state align 4 tag 3
  store.4 $0, v4 align 4
  br b3(0)
b3(v5:i32):
  v6:i32 = icmp.slt v5, v1
  brif v6, b4, b5
b4:
  v7:i32 = load.4u $0 align 4
  v8:i32 = mul v7, 3 nsw
  v9:i32 = add v8, 1 nsw
  store.4 $0, v9 align 4
  v10:i32 = add v5, 1 nsw
  br b3(v10) finite
b5:
  v11:i32 = load.4u $0 align 4
  store.4 @state, v11 align 4 tag 3
  br b6
b6:
  ret
}
```

## Notes

Every round has to store the variable, and nothing else in the loop may read or write its memory. The pass keeps the value in a frame slot, which [`promote`](promote.md) then turns into a register.

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-sink-loop-stores`.

## Source

The pass is in [`src/vir/pass/sink-loop-stores.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/sink-loop-stores.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/sink-loop-stores`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/sink-loop-stores).
