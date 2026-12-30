# Faster arithmetic: `-ffast-math`

`-ffast-math` allows shortcuts with floating-point numbers that can change the last digits of a result. It assumes that your program doesn't depend on NaN, infinity, the sign of zero, or the exact order of additions.

In `v++` it changes little so far. `sqrt` becomes a single instruction, because it no longer has to report errors through `errno`. Two macros, `__FAST_MATH__` and `__FINITE_MATH_ONLY__`, tell headers about the choice. Additions still happen in the order you wrote them, so you don't yet get the large gains in loops that clang and GCC give.

If the `sqrt` part is what you want, use [`-fno-math-errno`](math-errno.md) alone. It has none of the risks.

## Its parts

You can also ask for one permission at a time. `v++` accepts these, but they make no difference to simple functions yet:

| Option | Allows `v++` to assume or do |
| --- | --- |
| `-ffinite-math-only` | there's no NaN and no infinity |
| `-fno-signed-zeros` | `-0.0` and `0.0` are the same |
| `-fassociative-math` | additions can change order |
| `-freciprocal-math` | `x / y` can become `x * (1 / y)` |
| `-fapprox-func` | functions such as `sin` can be less exact |
| `-funsafe-math-optimizations` | the last four together |
