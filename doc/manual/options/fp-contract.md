# Multiply and add in one step: `-ffp-contract`

Many processors can compute `a * b + c` with one instruction. It's faster, and it rounds once instead of twice, so the result can differ in the last digit. `-ffp-contract` says when `v++` may use it.

| Setting | Effect |
| --- | --- |
| `off` | never: multiply, round, add, round |
| `on` | within one expression; this is the default |
| `fast` | also when the multiplication and the addition are in different statements |

```c
double f(double a, double b, double c) { return a * b + c; }
```

On x86-64, the processor needs to support it, so add `-mfma` or an [`-march`](march.md) that includes it. All arm64 processors do.

Use `off` when a program has to give exactly the same numbers on every machine.

## Limits

In C++, `v++` doesn't combine the two operations yet, whatever you choose. `std::fma` rounds once, as it should, but calls the C library instead of using the instruction. In C, `fast` does the same as `on`.
