# Carry computed by comparing: `-fno-carry-flags`

When an addition overflows, the processor remembers that in a flag. `v++` uses the flag for numbers of 128 bits, and when your code checks for overflow. `-fno-carry-flags` finds out by comparing the result instead.

```cpp
unsigned __int128 add(unsigned __int128 a, unsigned __int128 b) {
  return a + b;
}
```

This is the result of `-O2`:

```asm
_Z3addoo:
  addq    %rdx, %rdi
  adcq    %rcx, %rsi
  movq    %rdi, %rax
  movq    %rsi, %rdx
  retq
```

With `-fno-carry-flags`, the carry is computed by a comparison and added:

```asm
_Z3addoo:
  leaq    (%rdi,%rdx,1), %rax
  addq    %rsi, %rcx
  xorl    %edx, %edx
  cmpq    %rdi, %rax
  setb    %dl
  leaq    (%rcx,%rdx,1), %rdx
  retq
```

## When to use it

The step is on at every level from `-O1`. Turn it off to find out whether it's the reason for a problem. If your program goes wrong with optimization and works with this option, [report it](../problems.md) and say so.

Only `v++` has this option, so don't leave it in a build that also uses other compilers.

[`carry-chains`](../passes/carry-chains.md) and [`carry-placement`](../passes/carry-placement.md) show what happens inside the optimizer.
