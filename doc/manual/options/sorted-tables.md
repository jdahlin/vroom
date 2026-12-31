# Loop over a sorted table: `-fno-sorted-tables`

When a loop looks for a place in a constant table, and the table is sorted, `v++` searches it by halves. `-fno-sorted-tables` keeps the loop.

```c
static const unsigned short limits[20] = {
    3,   7,   12,   20,   33,   54,   88,    143,   232,   376,
    609, 986, 1596, 2583, 4180, 6764, 10945, 30000, 60000, 65535};

unsigned bucket(unsigned v) {
  unsigned i;
  for (i = 0; i < 20; i++)
    if (v <= limits[i])
      break;
  return i;
}
```

This is the loop as written, with `-fno-sorted-tables`, in [VIR](../vir/index.md), the form in which `v++` optimizes:

```rust
b1(v3:i64, v4:i64):
  v5:i32 = icmp.uge v3, 40
  brif v5, b4, b2
b2:
  v6:ptr = ptradd v2, v3
  v7:i32 = load.2u v6 align 2 tag 2
  v8:i32 = icmp.ugt v1, v7
  brif v8, b3, b4
b3:
  v9:i64 = add v3, 2
  v10:i64 = add v4, 1
  br b1(v9, v10) finite
```

Without the option, there's no loop. `v++` repeats these lines six times, with smaller and smaller steps:

```rust
  v9:i64 = add v8, 4
  v10:i64 = mul v9, 2
  v11:ptr = ptradd @limits, v10
  v12:i32 = load.2u v11 align 2 tag 2
  v13:i32 = icmp.ugt v1, v12
  v14:i64 = add v8, 5
  v15:i64 = select v13, v14, v8
```

As written, the loop looks at up to 20 numbers. `v++` needs about seven comparisons, whatever `v` is. If nearly all your values are found at the start of the table, the plain loop can be faster, and this option gives it back.

The step only works in C so far.

## When to use it

The step is on at `-O2`, `-O3`, `-Os`, and `-Oz`. Turn it off to find out whether it's the reason for a problem. If your program goes wrong with optimization and works with this option, [report it](../problems.md) and say so.

Only `v++` has this option, so don't leave it in a build that also uses other compilers.

[`sorted-table`](../passes/sorted-table.md) shows what happens inside the optimizer.
