# Registers saved at the start: `-fno-shrink-wrap`

A function has to save some registers before it uses them. `v++` does that only on the paths that need it. `-fno-shrink-wrap` saves them at the start of the function.

```cpp
int ready();
void work(int);

void start(int n) {
  if (n == 0)
    return;
  work(ready() + n);
  work(n);
}
```

`n` is needed after the call to `ready`, so it has to be in a register that a call doesn't change. `start` must save that register first, and restore it before it returns. Called with 0, it does neither. With `-fno-shrink-wrap`, it does both every time.

This happens when registers are chosen, after the last step on [VIR](../vir/index.md). To see it, compare the [assembly code](assembly.md) with and without the option.

GCC has this option too, and clang doesn't.

## When to use it

The step is on at every level from `-O1`. Turn it off to find out whether it's the reason for a problem. If your program goes wrong with optimization and works with this option, [report it](../problems.md) and say so.
