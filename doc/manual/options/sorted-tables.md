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

As written, the loop looks at up to 20 numbers. `v++` needs about seven comparisons, whatever `v` is. If nearly all your values are found at the start of the table, the plain loop can be faster, and this option gives it back.

The step only works in C so far.

## When to use it

The step is on at `-O2`, `-O3`, `-Os`, and `-Oz`. Turn it off to find out whether it's the reason for a problem. If your program goes wrong with optimization and works with this option, [report it](../problems.md) and say so.

Only `v++` has this option, so don't leave it in a build that also uses other compilers.

[`sorted-table`](../passes/sorted-table.md) shows what happens inside the optimizer.
