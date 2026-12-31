# Registers saved at the start: `-fno-shrink-wrap`

A function has to save some registers before it uses them. `v++` does that only on the paths that need it. `-fno-shrink-wrap` saves them at the start of the function.

```cpp
int ready();
void work(int);

void start(int n) {
  if (n == 0)
    return;
  work(ready() + n);
  work(n);
}
```

This is the result of `-O2`:

```asm
_Z5starti:
  testl   %edi, %edi
  jne     .L1
  retq
.L1:
  pushq   %rbx
  movq    %rdi, %rbx
  callq   _Z5readyv
  leal    (%rax,%rbx,1), %edi
  callq   _Z4worki
  movq    %rbx, %rdi
  popq    %rbx
  jmp     _Z4worki
```

Called with 0, this function returns without saving anything. With `-fno-shrink-wrap`, it saves and restores `rbx` even then:

```asm
_Z5starti:
  pushq   %rbx
  movq    %rdi, %rbx
  testl   %ebx, %ebx
  jne     .L1
  jmp     .L2
.L1:
  callq   _Z5readyv
  leal    (%rax,%rbx,1), %edi
  callq   _Z4worki
  movq    %rbx, %rdi
  popq    %rbx
  jmp     _Z4worki
.L2:
  popq    %rbx
  retq
```

GCC has this option too, and clang doesn't.

## When to use it

The step is on at every level from `-O1`. Turn it off to find out whether it's the reason for a problem. If your program goes wrong with optimization and works with this option, [report it](../problems.md) and say so.
