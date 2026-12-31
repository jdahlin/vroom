# Conversions that change nothing: `-fno-redundant-extensions`

Converting a small number to a larger type clears or copies the upper bits. `v++` leaves that out when it knows that they're right already. `-fno-redundant-extensions` always does the conversion.

```cpp
unsigned next(unsigned char x) {
  return (x >> 4) & 0xff;
}
```

This is the result of `-O2`:

```asm
_Z4nexth:
  sarl    $4, %edi
  movq    %rdi, %rax
  retq
```

With `-fno-redundant-extensions`, `x` is extended first, and the mask at the end is there too:

```asm
_Z4nexth:
  movzbl  %dil, %eax
  sarl    $4, %eax
  andl    $255, %eax
  retq
```

The function that calls `next` has already extended `x`.

## When to use it

The step is on at every level from `-O1`. Turn it off to find out whether it's the reason for a problem. If your program goes wrong with optimization and works with this option, [report it](../problems.md) and say so.

Only `v++` has this option, so don't leave it in a build that also uses other compilers.

[`redundant-extensions`](../passes/redundant-extensions.md) shows what happens inside the optimizer.
