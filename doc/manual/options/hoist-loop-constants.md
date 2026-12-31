# Constants loaded in the loop: `-fno-hoist-loop-constants`

`v++` loads the constants that a loop needs once, before the loop. `-fno-hoist-loop-constants` loads them where they're used.

```cpp
void grow(double *v, int n) {
  for (int i = 0; i < n; i++)
    v[i] = v[i] * 3.7;
}
```

This is the result of `-O1`:

```asm
_Z4growPdi:
  movslq  %esi, %rsi
  shlq    $3, %rsi
  testq   %rsi, %rsi
  jle     .L2
  movsd   .LCPI4_0(%rip), %xmm0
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

With `-fno-hoist-loop-constants`, 3.7 is read from memory in every round:

```asm
_Z4growPdi:
  movslq  %esi, %rsi
  shlq    $3, %rsi
  testq   %rsi, %rsi
  jle     .L2
  movl    $0, %eax
.L1:
  movsd   .LCPI4_0(%rip), %xmm15
  movsd   0(%rdi,%rax,1), %xmm0
  mulsd   %xmm15, %xmm0
  movsd   %xmm0, (%rdi,%rax,1)
  addq    $8, %rax
  cmpq    %rsi, %rax
  jl      .L1
.L2:
  retq
```

## When to use it

The step is on at every level from `-O1`. Turn it off to find out whether it's the reason for a problem. If your program goes wrong with optimization and works with this option, [report it](../problems.md) and say so.

Only `v++` has this option, so don't leave it in a build that also uses other compilers.

[`hoist-loop-constants`](../passes/hoist-loop-constants.md) shows what happens inside the optimizer.
