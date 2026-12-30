# Inlining: `-fno-inline`

From `-O1` on, `v++` copies small functions into the place where they're called, which saves the call and lets it simplify the result. `-fno-inline` stops that.

This helps when you use a profiler or a debugger on an optimized program and want to see every function by its name:

```sh
v++ -O2 -g -fno-inline main.cpp -o main
```

Functions marked `__attribute__((always_inline))` are still inlined. To keep only one function apart, leave the option out and mark that function `__attribute__((noinline))`.

`-fno-inline-functions` does the same as `-fno-inline`.
