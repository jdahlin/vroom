# Loop test at the top: `-fno-rotate-loops`

`v++` moves the test of a loop to its end. Each round then has one jump instead of two. `-fno-rotate-loops` leaves the test where you wrote it.

```cpp
struct Node { Node *next; };

Node *last(Node *node) {
  while (node->next)
    node = node->next;
  return node;
}
```

This is the result of `-O2`:

```asm
_Z4lastP4Node:
  movq    (%rdi), %rax
  testq   %rax, %rax
  jne     .L2
  movq    %rdi, %rax
  retq
.L1:
  movq    %rcx, %rax
.L2:
  movq    (%rax), %rcx
  testq   %rcx, %rcx
  jne     .L1
  retq
```

With `-fno-rotate-loops`, the loop ends in a `jmp` back to the test, and the test has a jump of its own:

```asm
_Z4lastP4Node:
.L1:
  movq    (%rdi), %rax
  testq   %rax, %rax
  je      .L2
  movq    %rax, %rdi
  jmp     .L1
.L2:
  movq    %rdi, %rax
  retq
```

The rotated loop needs a copy of the test in front of it, so it can be a little larger.

## When to use it

The step is on at every level from `-O1`. Turn it off to find out whether it's the reason for a problem. If your program goes wrong with optimization and works with this option, [report it](../problems.md) and say so.

Only `v++` has this option, so don't leave it in a build that also uses other compilers.

[`rotate-loops`](../passes/rotate-loops.md) shows what happens inside the optimizer.
