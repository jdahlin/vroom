# Pointer to another type: `-Wincompatible-pointer-types`

You use a pointer to one type where C expects a pointer to another.

```c
void add(long *total, int n) { *total += n; }

int sum(void) {
  int total = 0;
  add(&total, 5);
  return total;
}
```

```console
$ v++ -x c -c total.c
total.c:5:7: error: incompatible pointer types passing 'int *' to parameter of type 'long *' [-Wincompatible-pointer-types]
    1 | void add(long *total, int n) { *total += n; }
      |                - passing argument to parameter 'total' here
  ...
    5 |   add(&total, 5);
      |       ^~~~~~
total.c:1:16: note: passing argument to parameter 'total' here
1 error generated.
```

`add` writes eight bytes, and `total` has four, so it overwrites what's next to it. The two types have to be the same:

```c
void add(long *total, int n) { *total += n; }

int sum(void) {
  long total = 0;
  add(&total, 5);
  return total;
}
```

Pointers to functions have the name `-Wincompatible-function-pointer-types`. It's an error as well. You often get it when a callback has the wrong parameters, and a cast to quiet it can crash the program when the callback runs.

`-Wincompatible-pointer-types-discards-qualifiers` is a warning and not an error. It means that you pass a `const` pointer to something that may write through it. Add `const` to the parameter if the function only reads.

In C++, all of these are errors that you can't turn off.

## Turn it on or off

In C, it's an error by default. `-Wno-error=incompatible-pointer-types` makes it a warning. `-Wno-incompatible-pointer-types` accepts the code without a word.
