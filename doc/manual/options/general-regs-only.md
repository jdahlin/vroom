# No vector registers: `-mgeneral-regs-only`

`-mgeneral-regs-only` keeps `v++` away from vector and floating-point registers. Kernels and interrupt handlers use it, because saving those registers at every interruption would take too long.

Without the option, `v++` may use a vector register even to copy a structure. With it, the copy goes through ordinary registers.

A function that needs floating point can't be compiled this way:

```console
$ v++ -mgeneral-regs-only -c mean.cpp
mean.cpp:1:1: error: cannot compile function '_Z4meanPKdi': VIR x86-64: no SIMD
```

Put such functions in a file of their own, compiled without the option.
