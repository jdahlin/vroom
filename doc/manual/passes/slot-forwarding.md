# `slot-forwarding`

`slot-forwarding` replaces a load from a frame slot with the value that was just stored there.

## Example

```cpp
void show(int *);

int before(int x) {
  int v = x;
  int first = v;
  show(&v);
  return first;
}
```

Compiled with `-O2`, the function looks like this in VIR before `slot-forwarding` runs:

```rust hl_lines="9"
func @_Z6beforei %s0 {
  slot $0 size 4 align 4
b0:
  v0:i64 = param 0.0
  v1:i32 = trunc v0
  v2:i64 = ext.4s v1
  v3:i32 = trunc v2
  store.4 $0, v3 align 4 tag 3
  v4:i64 = load.4s $0 align 4 tag 3
  v5:i32 = trunc v4
  call @_Z4showPi %s1 ($0:ptr)
  v6:i64 = ext.4s v5
  v7:i32 = trunc v6
  v8:i64 = ext.4u v7
  ret v8
}
```

And after:

```rust hl_lines="9"
func @_Z6beforei %s0 {
  slot $0 size 4 align 4
b0:
  v0:i64 = param 0.0
  v1:i32 = trunc v0
  v2:i64 = ext.4s v1
  v3:i32 = trunc v2
  store.4 $0, v3 align 4 tag 3
  v4:i64 = ext.4s v3
  v5:i32 = trunc v4
  call @_Z4showPi %s1 ($0:ptr)
  v6:i64 = ext.4s v5
  v7:i32 = trunc v6
  v8:i64 = ext.4u v7
  ret v8
}
```

## When it runs

It runs at every level. It works for every architecture.

You can't turn it off, because the code generator relies on it.

## Source

The pass is in [`src/vir/pass/slot-forwarding.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/slot-forwarding.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/slot-forwarding`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/slot-forwarding).
