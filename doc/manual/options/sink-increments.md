# Addition in `p++` done early: `-fno-sink-increments`

In `*p++`, the old value of `p` is used and the new one is kept. `v++` does the addition after the last use of the old value, so that both fit in one register. `-fno-sink-increments` does the addition first.

```cpp
void copy(char *to, const char *from) {
  do {
    *to++ = *from;
  } while (*from++);
}
```

This is the result of `-O2`:

```asm
_Z4copyPcPKc:
.L1:
  movsbq  (%rsi), %rax
  movb    %al, (%rdi)
  addq    $1, %rdi
  cmpb    $0, (%rsi)
  leaq    1(%rsi), %rsi
  jne     .L1
  retq
```

With `-fno-sink-increments`, the old and the new pointers need registers of their own, and are copied at the end of each round:

```asm
_Z4copyPcPKc:
.L1:
  movsbq  (%rsi), %rax
  leaq    1(%rdi), %rcx
  movb    %al, (%rdi)
  leaq    1(%rsi), %rax
  movsbq  (%rsi), %rdx
  movq    %rcx, %rdi
  movq    %rax, %rsi
  testl   %edx, %edx
  jne     .L1
  retq
```

## When to use it

The step is on at every level from `-O1`. Turn it off to find out whether it's the reason for a problem. If your program goes wrong with optimization and works with this option, [report it](../problems.md) and say so.

Only `v++` has this option, so don't leave it in a build that also uses other compilers.

[`increment-sink`](../passes/increment-sink.md) shows what happens inside the optimizer.
