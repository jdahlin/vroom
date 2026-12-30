# Calls at the end of a function: `-fno-optimize-sibling-calls`

When the last thing a function does is to call another, `v++` jumps there instead of calling. The first function is then finished and takes no space on the stack.

```cpp
int g(int);
int f(int n) { return g(n + 1); }
```

At `-O2`, `f` ends in `jmp` and not in `call`. The price is that a debugger or profiler doesn't show `f` while `g` runs, since `f` is gone.

`-fno-optimize-sibling-calls` keeps the call, and your stack traces are complete. Be careful with functions that rely on the jump: a deep recursion that ran in constant space can now run out of stack.
