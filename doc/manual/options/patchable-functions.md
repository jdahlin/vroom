# Room for patches: `-fpatchable-function-entry`

`-fpatchable-function-entry=N` puts `N` do-nothing instructions at the start of each function. A tool can write a jump over them while the program runs, to replace the function or to trace it. The Linux kernel uses this for its tracer and for live patches.

```sh
v++ -O2 -fpatchable-function-entry=5,2 -c driver.c
```

The second number says how many of them go before the function's address. Here there are two before and three after.

On arm64, it isn't implemented, and you get a warning.
