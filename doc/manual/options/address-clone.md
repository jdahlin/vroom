# Shared addresses: `-fno-address-clone`

An x86-64 instruction can add a pointer, an index, and a constant by itself. `v++` therefore gives each access the whole computation, even when several use the same address. `-fno-address-clone` computes the address once and shares it.

```cpp
struct Node { long pad[20]; long count[8]; };

long swap(Node *n, long i, long with) {
  long before = n->count[i];
  n->count[i] = with;
  return before;
}
```

This is the result of `-O2`:

```asm
_Z4swapP4Nodell:
  movq    160(%rdi,%rsi,8), %rax
  movq    %rdx, 160(%rdi,%rsi,8)
  retq
```

With `-fno-address-clone`, two instructions compute the address first:

```asm
_Z4swapP4Nodell:
  leaq    160(%rdi), %rax
  leaq    (%rax,%rsi,8), %rax
  movq    (%rax), %rcx
  movq    %rdx, (%rax)
  movq    %rcx, %rax
  retq
```

## When to use it

The step is on at every level from `-O1`. Turn it off to find out whether it's the reason for a problem. If your program goes wrong with optimization and works with this option, [report it](../problems.md) and say so.

Only `v++` has this option, so don't leave it in a build that also uses other compilers.

[`address-clone`](../passes/address-clone.md) and [`row-offsets`](../passes/row-offsets.md) show what happens inside the optimizer.
