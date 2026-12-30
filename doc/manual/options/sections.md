# Drop unused functions: `-ffunction-sections`

The linker can throw away what nobody uses, but only in whole sections, and normally all functions of a file share one. `-ffunction-sections` gives each function its own, and `-fdata-sections` does the same for variables.

```sh
v++ -Os -ffunction-sections -fdata-sections main.cpp util.cpp -Wl,--gc-sections -o main
```

You need `-Wl,--gc-sections` when you link, or nothing is removed. If you compile with [`-flto`](link-time-optimization.md), unused functions go away without these options.
