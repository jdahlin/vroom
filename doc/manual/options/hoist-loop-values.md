# Same result computed in every round: `-fno-hoist-loop-values`

When a loop computes the same thing in every round, `v++` moves that to the front of the loop. `-fno-hoist-loop-values` leaves it inside.

```cpp
void scale(double *v, int n, double x, double y) {
  for (int i = 0; i < n; i++)
    v[i] = v[i] * (x / y);
}
```

This is the result of `-O1`:

```asm
_Z5scalePdidd:
  movslq  %esi, %rsi
  shlq    $3, %rsi
  testq   %rsi, %rsi
  jle     .L2
  divsd   %xmm1, %xmm0
  movl    $0, %eax
.L1:
  movsd   0(%rdi,%rax,1), %xmm1
  mulsd   %xmm0, %xmm1
  movsd   %xmm1, (%rdi,%rax,1)
  addq    $8, %rax
  cmpq    %rsi, %rax
  jl      .L1
.L2:
  retq
```

The division happens once. With `-fno-hoist-loop-values`, it's in the loop, and a division is slow:

```asm
_Z5scalePdidd:
  movslq  %esi, %rsi
  shlq    $3, %rsi
  testq   %rsi, %rsi
  jle     .L2
  movl    $0, %eax
.L1:
  movaps  %xmm0, %xmm2
  divsd   %xmm1, %xmm2
  mulsd   0(%rdi,%rax,1), %xmm2
  movsd   %xmm2, (%rdi,%rax,1)
  addq    $8, %rax
  cmpq    %rsi, %rax
  jl      .L1
.L2:
  retq
```

## When to use it

The step is on at every level from `-O1`. Turn it off to find out whether it's the reason for a problem. If your program goes wrong with optimization and works with this option, [report it](../problems.md) and say so.

Only `v++` has this option, so don't leave it in a build that also uses other compilers.

[`hoist-loop-values`](../passes/hoist-loop-values.md) shows what happens inside the optimizer.
