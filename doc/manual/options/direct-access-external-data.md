# Direct use of other files' variables: `-fdirect-access-external-data`

By default, `v++` makes programs that can be loaded at any address. In such a program, a file that uses another file's variable first looks up the variable's address, in case a shared library has it. With `-fdirect-access-external-data`, the code goes to the variable directly.

```cpp
extern int counter;

int next() { return counter + 1; }
```

```sh
v++ -O2 -fdirect-access-external-data -c next.cpp
```

By default, `next` looks up the address of `counter` first:

```asm
movq	counter@GOTPCREL(%rip), %rcx
movl	(%rcx), %eax
leal	1(%rax), %eax
```

With the option, it doesn't:

```asm
movl	counter(%rip), %eax
leal	1(%rax), %eax
```

It's worth trying for a program made of many C files that share variables. CPython runs 1% fewer instructions with it. GCC does this by default on x86-64. Link-time optimization knows which variables belong to the program, so it doesn't need the option.

## When a shared library has the variable

The program still works. When it starts, the system copies the variable into the program, and the library uses that copy. This fails for a library that was built to use its own variable directly, for example with [`-fno-semantic-interposition`](semantic-interposition.md) or protected visibility: then the two no longer see the same variable. Leave the option out for a program that uses variables of such a library.

The option changes nothing in code for shared libraries (`-fPIC`). `-fno-direct-access-external-data` is the default, and also makes a program at a [fixed address](pie.md) look up the variables.
