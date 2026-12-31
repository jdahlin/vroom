# Local type never used: `-Wunused-local-typedef`

You've named a type inside a function and never used the name.

```c
long sum(const int *v, int n) {
  typedef long Total;
  int total = 0;
  for (int i = 0; i < n; i++)
    total += v[i];
  return total;
}
```

```console
$ v++ -x c -Wall -c sum.c
sum.c:2:16: warning: unused typedef 'Total' [-Wunused-local-typedef]
    2 |   typedef long Total;
      |                ^
1 warning generated.
```

Look for the place that should use it. Here the sum was meant to be a `long`, so that it doesn't overflow:

```c
long sum(const int *v, int n) {
  typedef long Total;
  Total total = 0;
  for (int i = 0; i < n; i++)
    total += v[i];
  return total;
}
```

If there's no such place, delete the line.

## Turn it on or off

In C, `-Wall` turns it on, or `-Wunused-local-typedef` alone. `-Wno-unused-local-typedef` turns it off. In C++, `v++` doesn't give it yet.
