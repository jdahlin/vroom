# Arithmetic on a `void *`: `-Wgnu-pointer-arith`

You add a number to a `void *`. Standard C doesn't say how far that moves, since `void` has no size. GCC counts in bytes, and so does `v++`.

```c
void *skip(void *data, int bytes) { return data + bytes; }
```

```console
$ v++ -x c -pedantic -c skip.c
skip.c:1:49: warning: arithmetic on a pointer to void is a GNU extension [-Wgnu-pointer-arith]
    1 | void *skip(void *data, int bytes) { return data + bytes; }
      |                                                 ^
1 warning generated.
```

Cast to `char *` to say that you mean bytes:

```c
void *skip(void *data, int bytes) { return (char *)data + bytes; }
```

`sizeof(void)` is the same idea, and gives 1. That warning is called `-Wpointer-arith`.

## Turn it on or off

In C, `-pedantic` turns it on, or `-Wgnu-pointer-arith` alone. `-Wno-gnu-pointer-arith` turns it off. In C++, the same code is an error.
