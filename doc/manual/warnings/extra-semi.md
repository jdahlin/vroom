# Extra semicolon: `-Wextra-semi`

You've written a semicolon where C doesn't want one, after a function or between the members of a structure.

```c
int twice(int n) { return 2 * n; };
```

```console
$ v++ -x c -pedantic -c twice.c
twice.c:1:35: warning: extra ';' outside of a function [-Wextra-semi]
    1 | int twice(int n) { return 2 * n; };
      |                                   ^
1 warning generated.
```

It does no harm, but strict compilers complain. Remove it:

```c
int twice(int n) { return 2 * n; }
```

If it comes from a macro that defines a function, leave the last brace or semicolon out of the macro.

## Turn it on or off

In C, `-pedantic` turns it on. `-Wno-extra-semi` turns it off. In C++, `v++` doesn't give it yet.
