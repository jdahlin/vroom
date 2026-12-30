# Too many initial values: `-Wexcess-initializers`

You've given an array or structure more values than it has room for. The extra ones are dropped.

```c
int primes[4] = {2, 3, 5, 7, 11};
```

```console
$ v++ -x c -c primes.c
primes.c:1:30: warning: excess elements in array initializer [-Wexcess-initializers]
    1 | int primes[4] = {2, 3, 5, 7, 11};
      |                              ^~
1 warning generated.
```

Leave out the size, and the compiler counts for you:

```c
int primes[] = {2, 3, 5, 7, 11};
```

You get the same warning when a text is too long for its `char` array. Remember the zero at the end, which takes one more. In C++, too many values is an error.

## Turn it on or off

In C, it's on by default. `-Wno-excess-initializers` turns it off.
