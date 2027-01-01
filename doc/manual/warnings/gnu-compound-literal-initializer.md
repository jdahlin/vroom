# Array copied from a compound literal: `-Wgnu-compound-literal-initializer`

You give an array its values through `(int[]){...}`, which makes a second array and copies it. GCC added that to C.

```c
int primes[] = (int[]){2, 3, 5, 7};
```

```console
$ v++ -x c -pedantic -c primes.c
primes.c:1:5: warning: initialization of an array of type 'int[]' from a compound literal of type 'int[4]' is a GNU extension [-Wgnu-compound-literal-initializer]
    1 | int primes[] = (int[]){2, 3, 5, 7};
      |     ^
1 warning generated.
```

The part in parentheses isn't needed:

```c
int primes[] = {2, 3, 5, 7};
```

## Turn it on or off

In C, `-pedantic` turns it on, or `-Wgnu-compound-literal-initializer` alone. `-Wno-gnu-compound-literal-initializer` turns it off. In C++, the same code is an error.
