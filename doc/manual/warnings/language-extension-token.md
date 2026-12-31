# Word that standard C doesn't have: `-Wlanguage-extension-token`

You use a word such as `typeof` or `asm`, which GCC added to C.

```c
int next(int number) {
  typeof(number) result = number + 1;
  return result;
}
```

```console
$ v++ -x c -pedantic -c swap.c
swap.c:2:3: warning: extension used [-Wlanguage-extension-token]
    2 |   typeof(number) result = number + 1;
      |   ^
1 warning generated.
```

Here, you can name the type:

```c
int next(int number) {
  int result = number + 1;
  return result;
}
```

`typeof` is part of the language since C23, so `-std=c23` accepts it without a warning. With an older standard by its strict name, such as `-std=c17`, neither `typeof` nor `asm` is a word that `v++` knows. Write `__typeof__` or `__asm__` there. Those work everywhere, and give no warning.

## Turn it on or off

In C, `-pedantic` turns it on, or `-Wlanguage-extension-token` alone. `-Wno-language-extension-token` turns it off. In C++, `v++` accepts the code without a warning.
