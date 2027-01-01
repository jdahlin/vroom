# Block used as a value: `-Wgnu-statement-expression`

You've put a block in parentheses, `({ ... })`, to use its last line as a value. GCC added that to C.

```c
int larger(int a, int b) {
  return ({ int c = a > b ? a : b; c; });
}
```

```console
$ v++ -x c -pedantic -c max.c
max.c:2:11: warning: use of GNU statement expression extension [-Wgnu-statement-expression]
    2 |   return ({ int c = a > b ? a : b; c; });
      |           ^
1 warning generated.
```

In most places, the statements can stand on their own:

```c
int larger(int a, int b) {
  int c = a > b ? a : b;
  return c;
}
```

It's popular in macros, because each argument can be computed once. When it comes from a macro, the warning is called `-Wgnu-statement-expression-from-macro-expansion`, so you can allow the ones in your headers and find the rest. An `inline` function does the same job in standard C.

## Turn it on or off

In C, `-pedantic` turns it on, or `-Wgnu-statement-expression` alone. `-Wno-gnu-statement-expression` turns it off. In C++, `v++` accepts the code without a warning.
