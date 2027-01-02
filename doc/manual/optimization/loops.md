# Loops

Most programs spend most of their time in a few loops. `v++` moves work out of them, does several rounds at once, and uses vector instructions.

## Work that doesn't change

If a calculation gives the same result in every round, it's done once in front of the loop. That goes for arithmetic, for the addresses of rows in a table, and for loads from memory that the loop doesn't write. The [`hoist-loop-values`](../passes/hoist-loop-values.md) and [`hoist-loop-loads`](../passes/hoist-loop-loads.md) passes do that.

A call to a function that the compiler can't see prevents this for loads, since the function could change the memory. That's why it pays to read a global variable into a local one before the loop.

## Vector instructions

With `-O2`, a loop like this one adds four numbers with each instruction:

```cpp
int sum(const int *v, int n) {
  int total = 0;
  for (int i = 0; i < n; i++)
    total += v[i];
  return total;
}
```

<figure class="vd-figure">
--8<-- "doc/manual/diagrams/vectorize.svg"
</figure>

The original loop is still there, for the numbers that are left at the end.

A loop that writes to one array and reads another has a second use for it:

```cpp
void add(int *a, const int *b, int n) {
  for (int i = 0; i < n; i++)
    a[i] += b[i];
}
```

If `a` and `b` overlap, the order of the additions matters. The program checks this before it starts, and takes the original loop if they do. With `__restrict` on the pointers, you promise that they don't.

### Ask why a loop wasn't vectorized

`-fvir-vectorize-report` prints a line for each inner loop. Put `add` in a file together with this function:

```cpp
int log(int);

void call(int *a, int n) {
  for (int i = 0; i < n; i++)
    a[i] = log(a[i]);
}
```

```console
$ v++ -O2 -fvir-vectorize-report -c loops.cpp
vec: _Z3addPiPKii: loop b1: vectorized
vec: _Z3addPiPKii: loop b10: no: the rest of a loop, and not of bytes
vec: _Z4callPii: loop b1: no: an instruction with effects (a call, a block copy, an atomic)
```

The names are mangled, and `b1` is the loop's first block in [VIR](../vir/index.md). The second line is about the loop for the rounds that are left, so it's nothing to worry about.

A loop is a good candidate if it:

- is the innermost one
- has no call that's left after inlining
- goes through its arrays with a constant step
- ends only when its counter reaches the limit

There's an exception to the last one. A loop that searches for a value and stops when it finds it uses vector instructions too. [`search-loops`](../passes/search-loops.md) describes which.

A sum of small integers, of the products of two arrays of them, or of the differences between two arrays of bytes, as in `total += a[i] * b[i]` with `signed char` arrays, takes eight elements at a time or more.

A sum of `float` or `double` values is added in the order you wrote, one after the other, because another order could round differently. Only the rest of such a loop gets faster.

[`-fvectorize`](../options/vectorize.md) has the options, also for wider vectors.

## Unrolling

A loop with few rounds, whose number is known, is written out completely. For other small loops, two, four, or eight rounds become one, so the program tests the condition less often. See [`-funroll-loops`](../options/unroll-loops.md).

## Search in a sorted table

If a loop looks through a constant, sorted array for the first element that's large enough, it's replaced by a binary search. This works in C, for arrays with 8 to 1,024 integers. In C++, many such loops aren't recognized yet. [`sorted-table`](../passes/sorted-table.md) shows an example.
