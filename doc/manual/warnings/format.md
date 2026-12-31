# `printf` arguments that don't match: `-Wformat`

The format string of a `printf` call doesn't match the arguments after it.

```c
int printf(const char *format, ...);

void show(long count) { printf("%d items\n", count); }
```

```console
$ v++ -x c --target=aarch64-linux-gnu -c items.c
items.c:3:46: warning: format specifies type 'int' but the argument has type 'long' [-Wformat]
    3 | void show(long count) { printf("%d items\n", count); }
      |                                 ~~           ^~~~~
      |                                 %ld
1 warning generated.
```

`printf` can't see the types, so it trusts the format. `%d` reads an `int`, and `count` is a `long`. A large number comes out wrong, and `%s` with a number crashes. The line below the code shows what to write:

```c
int printf(const char *format, ...);

void show(long count) { printf("%ld items\n", count); }
```

Related mistakes have names of their own:

| Warning | Finds |
| --- | --- |
| `-Wformat-insufficient-args` | fewer arguments than the format needs |
| `-Wformat-extra-args` | arguments that the format doesn't use |
| `-Wformat-invalid-specifier` | a letter that `printf` doesn't know |

For your own function that takes a format, add `__attribute__((format(printf, 1, 2)))`. The numbers say which parameter is the format and which is the first argument.

## Limits

`v++` checks formats only in C, and only when it compiles for arm64 Linux or macOS. On x86-64 it says nothing. To check a program there, compile it once with clang or GCC.

## Turn it on or off

In C, it's on by default for the systems that have it. `-Wno-format` turns it off. In C++, `v++` doesn't give it yet.
