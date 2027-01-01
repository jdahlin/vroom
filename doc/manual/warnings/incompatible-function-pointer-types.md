# Callback with the wrong parameters: `-Wincompatible-function-pointer-types`

You pass a function to code that expects one with other parameters or another result.

```c
void sort(int *numbers, int count,
          int (*compare)(const void *, const void *));

int by_size(const int *a, const int *b) { return *a - *b; }

void sort_all(int *numbers, int count) { sort(numbers, count, by_size); }
```

```console
$ v++ -x c -c sort.c
sort.c:6:63: error: incompatible function pointer types passing 'int (const int *, const int *)' to parameter of type 'int (*)(const void *, const void *)' [-Wincompatible-function-pointer-types]
    2 |           int (*compare)(const void *, const void *));
      |                 - passing argument to parameter 'compare' here
  ...
    6 | void sort_all(int *numbers, int count) { sort(numbers, count, by_size); }
      |                                                               ^~~~~~~
sort.c:2:17: note: passing argument to parameter 'compare' here
1 error generated.
```

Take the parameters that the caller passes, and convert them inside:

```c
void sort(int *numbers, int count,
          int (*compare)(const void *, const void *));

int by_size(const void *a, const void *b) {
  return *(const int *)a - *(const int *)b;
}

void sort_all(int *numbers, int count) { sort(numbers, count, by_size); }
```

A cast at the call would quiet the message. The program can then crash when the callback runs, since the two sides disagree about the arguments.

## Turn it on or off

In C, it's an error by default. `-Wno-error=incompatible-function-pointer-types` makes it a warning. `-Wno-incompatible-function-pointer-types` accepts the code without a word. In C++, it's always an error.
