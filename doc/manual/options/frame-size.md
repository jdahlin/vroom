# Large stack frames: `-Wframe-larger-than`

`-Wframe-larger-than=BYTES` warns about each function that uses more of the stack than you allow. Threads often have small stacks, and kernels smaller ones still, so a forgotten buffer can crash a program far from the function that has it.

```console
$ v++ -Wframe-larger-than=1024 -c read.cpp
read.cpp:2:10: warning: stack frame size (4096) exceeds limit (1024) in 'f' [-Wframe-larger-than]
    2 | void f() {
      |          ^
1 warning generated.
```

The number covers one function. What a chain of calls uses together is the sum, and nothing checks that for you.

Inlining moves the variables of a small function into its caller, so the same code can pass at `-O0` and give a warning at `-O2`. Choose the limit for the level you ship.
