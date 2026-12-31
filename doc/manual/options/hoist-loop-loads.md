# Same value read in every round: `-fno-hoist-loop-loads`

When nothing in a loop can change a value in memory, `v++` reads it once, before the loop. `-fno-hoist-loop-loads` turns off the step that does this, and what follows from it.

```cpp
struct Image { int width, scale; };

void brighten(const Image *image, float *v, int n) {
  for (int i = 0; i < n; i++)
    v[i] = v[i] * image->scale;
}
```

This is the result of `-O1`:

```asm
_Z8brightenPK5ImagePfi:
  testl   %edx, %edx
  jle     .L2
  movl    4(%rdi), %eax
  xorps   %xmm0, %xmm0
  cvtsi2ssl %eax, %xmm0
  movslq  %edx, %rdx
  shlq    $2, %rdx
  movl    $0, %eax
.L1:
  movss   0(%rsi,%rax,1), %xmm1
  mulss   %xmm0, %xmm1
  movss   %xmm1, (%rsi,%rax,1)
  addq    $4, %rax
  cmpq    %rdx, %rax
  jl      .L1
.L2:
  retq
```

Both the read and the conversion to `float` are done before the loop. With `-fno-hoist-loop-loads`, the conversion stays inside. Another step of the optimizer still moves the read:

```asm
_Z8brightenPK5ImagePfi:
  testl   %edx, %edx
  jle     .L2
  movslq  %edx, %rdx
  shlq    $2, %rdx
  movl    4(%rdi), %eax
  movl    $0, %ecx
.L1:
  xorps   %xmm0, %xmm0
  cvtsi2ssl %eax, %xmm0
  mulss   0(%rsi,%rcx,1), %xmm0
  movss   %xmm0, (%rsi,%rcx,1)
  addq    $4, %rcx
  cmpq    %rdx, %rcx
  jl      .L1
.L2:
  retq
```

If the loop never ends because another thread is supposed to change the value, this option isn't the answer. Make the variable a `std::atomic`.

## When to use it

The step is on at every level from `-O1`. Turn it off to find out whether it's the reason for a problem. If your program goes wrong with optimization and works with this option, [report it](../problems.md) and say so.

Only `v++` has this option, so don't leave it in a build that also uses other compilers.

[`hoist-loop-loads`](../passes/hoist-loop-loads.md) and [`loop-carried-loads`](../passes/loop-carried-loads.md) show what happens inside the optimizer.
