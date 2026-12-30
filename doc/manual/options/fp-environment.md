# Floating-point environment: `-frounding-math` and `-ftrapping-math`

A program can call `fesetround` to change how numbers are rounded, and `fetestexcept` to ask whether something was divided by zero. The optimizer assumes that nobody does. These options tell it otherwise.

```c
double third(void) { return 1.0 / 3.0; }
```

Normally `v++` computes the answer when it compiles. With `-frounding-math`, the division stays in the program, because the answer depends on the rounding mode at the time.

| Option | For programs that |
| --- | --- |
| `-frounding-math` | change the rounding mode |
| `-ftrapping-math` | look at floating-point errors, or stop at them |
| `-ffp-exception-behavior=strict` | need every error to happen exactly as written |

`-ffp-exception-behavior` also takes `ignore`, the default, and `maytrap`.

## Limits

These work in C. In C++, `v++` accepts them and still computes such constants while compiling. If you need the rounding mode there, read the number from a `volatile` variable.
