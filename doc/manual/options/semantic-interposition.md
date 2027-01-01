# Direct calls in a library: `-fno-semantic-interposition`

On Linux, a program can replace a function of a shared library with its own. A library built with `-fPIC` allows for that: it calls even its own functions through a table. `-fno-semantic-interposition` promises that nobody replaces them, and the library then calls them directly.

```cpp
[[gnu::noinline]] int digit(char c) { return c - '0'; }

int number(const char *text) { return 10 * digit(text[0]) + digit(text[1]); }
```

```sh
v++ -O2 -fPIC -fno-semantic-interposition -c number.cpp
```

By default, `number` calls `digit` through the table:

```asm
callq	_Z5digitc@PLT
```

With the option, it calls `digit` directly:

```asm
callq	.L_Z5digitc$local
```

Programs that use the library see the same symbols as before. A program that does replace one of the functions only changes its own calls, and the library keeps using the original. Variables aren't affected, because a program can have the library's variable in its own memory.

## When functions really are replaced

By default, `v++` and clang assume that a replacement does the same as the original. They may therefore inline a function that somebody could replace. If a replacement does something else, use `-fsemantic-interposition`: the library then calls every function that it shows, and inlines none of them. GCC does that unless you tell it otherwise.

[Hiding symbols](visibility.md) helps in the same way as `-fno-semantic-interposition`, and makes the library smaller too.
