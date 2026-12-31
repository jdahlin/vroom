# Direct calls in a library: `-fno-semantic-interposition`

On Linux, a program can replace a function of a shared library with its own. A library built with `-fPIC` allows for that: it reaches even its own functions and variables through a table. `-fno-semantic-interposition` promises that nobody replaces them, and the library then uses them directly.

```cpp
int table[64];

int entry(int i) { return table[i & 63]; }
```

```sh
v++ -O2 -fPIC -fno-semantic-interposition -c table.cpp
```

By default, `entry` looks up the address of `table` first:

```asm
andl	$63, %edi
movq	table@GOTPCREL(%rip), %rcx
movl	(%rcx,%rdi,4), %eax
```

With the option, it knows where `table` is:

```asm
andl	$63, %edi
leaq	.Ltable$local(%rip), %rcx
movl	(%rcx,%rdi,4), %eax
```

Programs that use the library see the same symbols as before. A program that does replace one of them only changes its own calls, and the library keeps using the original.

## When functions really are replaced

By default, `v++` and clang assume that a replacement does the same as the original. They may therefore inline a function that somebody could replace. If a replacement does something else, use `-fsemantic-interposition`: the library then calls every function that it shows, and inlines none of them. GCC does that unless you tell it otherwise.

[Hiding symbols](visibility.md) helps in the same way as `-fno-semantic-interposition`, and makes the library smaller too.
