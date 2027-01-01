# Calls at the end of a function: `-fno-optimize-sibling-calls`

When the last thing a function does is to call another, `v++` jumps there instead of calling. The first function is then finished and takes no space on the stack.

```cpp
int g(int);
int f(int n) { return g(n + 1); }
```

At `-O2`, `f` ends in `jmp` and not in `call`. The drawing compares it with a function that still has work to do after the call:

<figure class="vd-figure">
--8<-- "doc/manual/diagrams/tail-call.svg"
</figure>

This matters most when a function calls itself. Each ordinary call takes more of the stack, and a jump takes none:

<figure class="vd-figure">
--8<-- "doc/manual/diagrams/tail-call-depth.svg"
</figure>

## When the call stays

`v++` keeps an ordinary call when the function isn't quite finished. That's the case if a destructor still has to run, or if another function may already have the address of a local variable. It also happens when the arguments need more space on the stack than the caller has.

## Turn it off

The price of the jump is that a debugger or profiler doesn't show `f` while `g` runs, since `f` is gone.

`-fno-optimize-sibling-calls` keeps the call, and your stack traces are complete. Be careful with functions that rely on the jump: a deep recursion that ran in constant space can now run out of stack.
