# Inline assembly

An `asm` statement puts instructions of your own into a C or C++ function. `v++` takes the same syntax as GCC and clang.

```c
#include <stdio.h>

int main(void)
{
    int number = 5, doubled;
    __asm__("leal (%1,%1), %0" : "=r"(doubled) : "r"(number));
    printf("%d\n", doubled);
}
```

```console
$ vcc double.c -o double
$ ./double
10
```

After the instructions come the outputs, the inputs, and then the registers and memory that the instructions change. The compiler doesn't read the instructions to find out, so an incomplete list gives a program that fails in strange ways.

## What works

| Part | Example |
| --- | --- |
| Outputs and inputs | `"=r"(x)`, `"+r"(x)`, `"=&r"(x)` |
| Names | `[sum] "=r"(x)`, and `%[sum]` in the text |
| The same place as an output | `"0"(x)` |
| Memory and constants | `"m"(x)`, `"i"(5)`, `"g"(x)` |
| What changes | `"memory"`, `"cc"`, and names of registers |
| Parts of a register | `%b0`, `%w0`, `%k0`, `%q0` |
| Result in a flag, x86-64 | `"=@ccz"(equal)` |
| Jump to a label in C | `asm goto`, also with outputs |
| Both ways to write x86-64 | `{addl $2, %0\|add %0, 2}` |
| Assembly outside of functions | `__asm__(".globl start");` |
| Variable in a given register | `register int x __asm__("ebx");` |
| Another name for a function | `int f(int) __asm__("my_f");` |

All of these work in C and C++.

On x86-64, `"a"` is one fixed register and `"x"` is an SSE register. On arm64, `"w"` is a floating-point or vector register, and `"Q"` is memory with a plain address.

## What doesn't work

* `"t"`, the top of the old floating-point stack of x86-64, is an error in C++.
* `"Yk"`, a mask register of AVX-512, is an error in both languages.
* `.intel_syntax` in the text, when it's followed by an operand such as `%0`, is an error.
* Assembly in Microsoft's style, `__asm mov eax, 1`, is an error.
* A variable outside of functions can't have a register of its own: `register long g __asm__("r15");`.

`v++` has its own assembler, and [Assembler and linker](../assembler-linker.md) says what it accepts.
