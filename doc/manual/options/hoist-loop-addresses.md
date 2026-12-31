# Same address computed in every round: `-fno-hoist-loop-addresses`

A loop often adds the same two parts of an address in each round. `v++` adds them once, before the loop. `-fno-hoist-loop-addresses` leaves that inside.

```cpp
double column(int n, const double (*a)[2000], const double *y) {
  double s = 0;
  for (int i = 0; i < n; i++)
    for (int j = 0; j < 2000; j++)
      s += a[j][i] * y[j];
  return s;
}
```

This is the result of `-O1`:

```asm
_Z6columniPA2000_KdPS_:
  movslq  %edi, %rdi
  shlq    $3, %rdi
  testq   %rdi, %rdi
  jg      .L1
  xorps   %xmm0, %xmm0
  retq
.L1:
  movl    $0, %eax
  xorps   %xmm0, %xmm0
.L2:
  leaq    (%rsi,%rax,1), %rcx
  movl    $0, %r8d
  movl    $0, %r9d
.L3:
  movsd   (%rcx,%r8,1), %xmm1
  mulsd   0(%rdx,%r9,1), %xmm1
  addsd   %xmm1, %xmm0
  addq    $16000, %r8
  addq    $8, %r9
  cmpq    $32000000, %r8
  jl      .L3
  addq    $8, %rax
  cmpq    %rdi, %rax
  jl      .L2
  retq
```

The inner loop walks down one column of a table. With `-fno-hoist-loop-addresses`, it has one more `leaq`:

```asm
_Z6columniPA2000_KdPS_:
  movslq  %edi, %rdi
  shlq    $3, %rdi
  testq   %rdi, %rdi
  jg      .L1
  xorps   %xmm0, %xmm0
  retq
.L1:
  xorps   %xmm0, %xmm0
  movl    $0, %eax
.L2:
  movl    $0, %ecx
  movl    $0, %r8d
.L3:
  leaq    (%rsi,%rcx,1), %r9
  movsd   (%r9,%rax,1), %xmm1
  mulsd   0(%rdx,%r8,1), %xmm1
  addsd   %xmm1, %xmm0
  addq    $16000, %rcx
  addq    $8, %r8
  cmpq    $32000000, %rcx
  jl      .L3
  addq    $8, %rax
  cmpq    %rdi, %rax
  jl      .L2
  retq
```

## When to use it

The step is on at every level from `-O1`. Turn it off to find out whether it's the reason for a problem. If your program goes wrong with optimization and works with this option, [report it](../problems.md) and say so.

Only `v++` has this option, so don't leave it in a build that also uses other compilers.

[`hoist-loop-addresses`](../passes/hoist-loop-addresses.md) shows what happens inside the optimizer.
