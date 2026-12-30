# `rotate-loops`

`rotate-loops` puts a loop's test at its end, behind a first test in front of the loop. Each round then has one jump instead of two.

## Example

```cpp
void step();
bool more();

void run() {
  while (more())
    step();
}

void repeat(volatile int *p) {
  for (int i = 0; i < 5000; i++)
    *p = i;
}
```

Compiled with `-O2`, `repeat` looks like this in VIR before `rotate-loops` runs:

```rust hl_lines="9-11"
func @_Z6repeatPVi %s0 {
b0:
  v0:ptr = param 0.0
  br b1(0)
b1(v1:i32):
  v2:i32 = icmp.slt v1, 5000
  brif v2, b2, b3
b2:
  store.4 v0, v1 volatile align 4
  v3:i32 = add v1, 1 nsw
  br b1(v3) finite
b3:
  ret
}
```

And after:

```rust hl_lines="4 7-8 12"
func @_Z6repeatPVi %s0 {
b0:
  v0:ptr = param 0.0
  v1:i32 = icmp.slt 0:i32, 5000:i32
  br b1(0)
b1(v2:i32):
  store.4 v0, v2 volatile align 4
  v3:i32 = add v2, 1 nsw
  v4:i32 = icmp.slt v3, 5000
  brif v4, b2, b3
b2:
  br b1(v3)
b3:
  ret
}
```

## Notes

`-fno-rotate-loops` turns it off.

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

To turn it off, use [`-fno-rotate-loops`](../options/other-optimizations.md).

## Source

The pass is in [`src/vir/pass/rotate-loops.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/rotate-loops.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/rotate-loops`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/rotate-loops).
