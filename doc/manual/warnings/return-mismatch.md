# `return` without a value: `-Wreturn-mismatch`

Your function promises a value, but one of its `return` statements has none.

```c
int find(const int *v, int n, int wanted) {
  for (int i = 0; i < n; i++)
    if (v[i] == wanted)
      return i;
  return;
}
```

```console
$ v++ -x c -c find.c
find.c:5:3: error: non-void function 'find' should return a value [-Wreturn-mismatch]
    5 |   return;
      |   ^
1 error generated.
```

The caller gets something arbitrary. Decide what the function should answer in that case:

```c
int find(const int *v, int n, int wanted) {
  for (int i = 0; i < n; i++)
    if (v[i] == wanted)
      return i;
  return -1;
}
```

If the `return` is missing altogether, the warning is [`-Wreturn-type`](return-type.md).

## Turn it on or off

In C, it's an error by default. `-Wno-error=return-mismatch` makes it a warning. `-Wno-return-mismatch` accepts the code without a word.
