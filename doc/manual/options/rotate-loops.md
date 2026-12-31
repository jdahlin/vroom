# Loop test at the top: `-fno-rotate-loops`

`v++` moves the test of a loop to its end. Each round then has one jump instead of two. `-fno-rotate-loops` leaves the test where you wrote it.

```cpp
struct Node { Node *next; };

Node *last(Node *node) {
  while (node->next)
    node = node->next;
  return node;
}
```

This is the result of `-O2` in [VIR](../vir/index.md), the form in which `v++` optimizes:

```rust hl_lines="6 7 8 10 11 12 13 14 15 16 17"
func @_Z4lastP4Node %s0 {
b0:
  v0:ptr = param 0.0
  v1:ptr = load.8 v0 align 8 tag 9
  v2:i32 = icmp.ne v1, 0x0
  brif v2, b2, b1
b1:
  ret v0
b2:
  br b3(v1)
b3(v3:ptr):
  v4:ptr = load.8 v3 align 8 tag 9
  v5:i32 = icmp.ne v4, 0x0
  brif v5, b4, b5
b4:
  br b3(v4)
b5:
  ret v3
}
```

With `-fno-rotate-loops`, each round goes through `b2` to get back to the test in `b1`:

```rust hl_lines="4 5 8 10 11"
func @_Z4lastP4Node %s0 {
b0:
  v0:ptr = param 0.0
  br b1(v0)
b1(v1:ptr):
  v2:ptr = load.8 v1 align 8 tag 9
  v3:i32 = icmp.ne v2, 0x0
  brif v3, b2, b3
b2:
  br b1(v2) finite
b3:
  ret v1
}
```

The rotated loop needs a copy of the test in front of it, so it can be a little larger.

## When to use it

The step is on at every level from `-O1`. Turn it off to find out whether it's the reason for a problem. If your program goes wrong with optimization and works with this option, [report it](../problems.md) and say so.

Only `v++` has this option, so don't leave it in a build that also uses other compilers.

[`rotate-loops`](../passes/rotate-loops.md) shows what happens inside the optimizer.
