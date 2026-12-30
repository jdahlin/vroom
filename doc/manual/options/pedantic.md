# Report extensions: `-pedantic`

`-pedantic` warns about code that only some compilers accept. Use it when your code has to build with others than clang, GCC, and `v++`.

```c
int f(void) { return ({ 1; }); }
```

```console
$ v++ -x c -std=c99 -pedantic -c f.c
f.c:1:23: warning: use of GNU statement expression extension [-Wgnu-statement-expression]
    1 | int f(void) { return ({ 1; }); }
      |                       ^
1 warning generated.
```

`-pedantic-errors` turns these warnings into errors.

`-ansi` sets the oldest edition instead, C89 or C++98, without extensions.

## Limits

This is mostly for C. In C++, `v++` warns about some extensions with or without the option, and `-pedantic` adds only a few, such as [named variadic macros](../warnings/variadic-macros.md). `-pedantic-errors` turns those that it knows into errors.
