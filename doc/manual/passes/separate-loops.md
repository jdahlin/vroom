# `separate-loops`

`separate-loops` tells two loops apart when both go back to the same block. The passes that follow can then work on the inner one by itself.

## Example

```cpp
struct Node { Node *next; int value; };

int all_bits(Node *n) {
  if (!n)
    return 0;
  if (n->value & 1)
    return all_bits(n->next);
  return n->value | all_bits(n->next);
}
```

Compiled with `-O2`, the function looks like this in VIR before `separate-loops` runs:

```rust hl_lines="8-10 18"
func @_Z8all_bitsP4Node %s0 {
b0:
  v0:ptr = param 0.0
  br b1(v0, 0)
b1(v1:ptr, v2:i32):
  v3:i32 = icmp.eq v1, 0x0
  brif v3, b2, b3
b2:
  v4:i64 = ext.4u v2
  ret v4
b3:
  v5:ptr = ptradd v1, 8
  v6:i32 = load.4u v5 align 8 tag 3
  v7:i32 = and v6, 1
  brif v7, b4, b5
b4:
  v8:ptr = load.8 v1 align 8 tag 9
  br b1(v8, v2)
b5:
  v9:ptr = load.8 v1 align 8 tag 9
  v10:i32 = or v2, v6
  br b1(v9, v10)
}
```

And after:

```rust hl_lines="6-7 17 22-24"
func @_Z8all_bitsP4Node %s0 {
b0:
  v0:ptr = param 0.0
  br b1(v0, 0)
b1(v1:ptr, v2:i32):
  br b2(v1)
b2(v3:ptr):
  v4:i32 = icmp.eq v3, 0x0
  brif v4, b6, b3
b3:
  v5:ptr = ptradd v3, 8
  v6:i32 = load.4u v5 align 8 tag 3
  v7:i32 = and v6, 1
  brif v7, b4, b5
b4:
  v8:ptr = load.8 v3 align 8 tag 9
  br b2(v8)
b5:
  v9:ptr = load.8 v3 align 8 tag 9
  v10:i32 = or v2, v6
  br b1(v9, v10)
b6:
  v11:i64 = ext.4u v2
  ret v11
}
```

## Notes

Here, [`tail-recursion`](tail-recursion.md) has made two loops of the two calls.

## When it runs

It runs from `-O1`: at `-O1`, `-Og`, `-O2`, `-O3`, `-Ofast`, `-Os` and `-Oz`. It works for every architecture.

No ordinary option turns it off. To see what it does for your program, leave it out with `-fvir-passes=-separate-loops`.

## Source

The pass is in [`src/vir/pass/separate-loops.cpp`](https://github.com/jdahlin/vroom/blob/main/src/vir/pass/separate-loops.cpp), and its row is in [`pass-table.cpp`](https://github.com/jdahlin/vroom/blob/main/src/codegen/vir/pass-table.cpp). Its tests are in [`src/test/vir/pass/separate-loops`](https://github.com/jdahlin/vroom/tree/main/src/test/vir/pass/separate-loops).
