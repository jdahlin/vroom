# `slot-address-loads`

`slot-address-loads` chooses between two loaded values instead of between two addresses. An inlined `std::min` or `std::max` returns a reference to one of its arguments, which would otherwise keep both in memory.

## Example

```cpp
static const int &smaller(const int &a, const int &b) {
  return b < a ? b : a;
}

int limit(int x) {
  return smaller(x, 100);
}
```

Compiled with `-O2`, `limit` looks like this in VIR before `slot-address-loads` runs:

```rust hl_lines="10 12-13"
func @_Z5limiti %s0 {
  slot $0 size 4 align 4
  slot $1 size 4 align 4 hint 0
b0:
  v0:i64 = param 0.0
  v1:i32 = trunc v0
  store.4 $0, v0 align 4
  store.4 $1, 100:i32 align 4 tag 3
  v2:i32 = icmp.sgt v1, 100
  v3:ptr = select v2, $1, $0
  br b1(v3)
b1(v4:ptr):
  v5:i64 = load.4u v4 align 4 tag 3
  ret v5
}
```

And after:

```rust hl_lines="10-12 14"
func @_Z5limiti %s0 {
  slot $0 size 4 align 4
  slot $1 size 4 align 4 hint 0
b0:
  v0:i64 = param 0.0
  v1:i32 = trunc v0
  store.4 $0, v0 align 4
  store.4 $1, 100:i32 align 4 tag 3
  v2:i32 = icmp.sgt v1, 100
  v3:i64 = load.4u $1 align 4
  v4:i64 = load.4u $0 align 4
  v5:i64 = select v2, v3, v4
  br b1(v5)
b1(v6:i64):
  ret v6
}
```

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-slot-address-loads`.

## Source

The pass is in [`src/vir/pass/slot-address-loads.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/slot-address-loads.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/slot-address-loads`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/slot-address-loads).
