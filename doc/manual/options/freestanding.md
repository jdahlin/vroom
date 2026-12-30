# Without a C library: `-ffreestanding`

`-ffreestanding` is for code that runs where there's no operating system, such as a kernel or firmware. It tells the compiler that a function called `strlen` or `printf` may be your own and do something else, so it doesn't replace calls to it or make up new ones.

Here's an example. At `-O2`, `v++` turns this loop into a call of `memset`, which is fast if you have one:

```cpp
void clear(char *p, int n) {
  for (int i = 0; i < n; i++)
    p[i] = 0;
}
```

With `-ffreestanding` it stays a loop. The macro `__STDC_HOSTED__` becomes 0, so headers can tell the difference.

This only affects compiling. To link without the system's libraries, add [`-nostdlib`](nostdlib.md).
