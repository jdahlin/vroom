# Checks for null: `-fno-delete-null-pointer-checks`

If your code uses a pointer and checks it afterward, `v++` removes the check. The pointer can't have been null, or the program would have crashed already.

```cpp
int f(int *p) {
  int value = *p;
  if (!p)
    return -1;
  return value;
}
```

At `-O2`, the function never returns -1. The real mistake here is the order: the check belongs before the first use.

`-fno-delete-null-pointer-checks` keeps such checks. It's for systems where address zero is ordinary memory, and for kernels, where such a read may not stop the program.
