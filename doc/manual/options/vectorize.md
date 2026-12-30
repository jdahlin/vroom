# Vectorized loops: `-fvectorize`

At `-O2`, `v++` rewrites suitable loops to handle several elements at once with SIMD instructions. This happens on its own, for a loop like this one:

```cpp
int sum(const int *v, int n) {
  int total = 0;
  for (int i = 0; i < n; i++)
    total += v[i];
  return total;
}
```

With the array in `v`, it works like this:

<figure class="vd-figure">
--8<-- "doc/manual/diagrams/vectorize.svg"
</figure>

`-fno-vectorize` turns it off. That's useful to find out whether vectorizing causes a problem, or to get smaller code. `-fno-slp-vectorize` turns off the same thing for code outside loops, such as four additions in a row.

## Use wider instructions

By default the code runs on any x86-64 processor, and handles four integers at a time. With `-mavx2` it handles eight. `-mprefer-vector-width=512` asks for sixteen on a processor with AVX-512, and `-mprefer-vector-width=128` goes back to four. See [Processor](march.md).

A loop that adds up `float` or `double` values keeps the additions in the order you wrote, one after the other, because another order could round differently. Such a loop gains little.

[Loops](../optimization/loops.md#vector-instructions) explains which loops are suitable, and how to find out why one wasn't vectorized.

`-ftree-vectorize` and `-ftree-slp-vectorize` are GCC's names for these options.
