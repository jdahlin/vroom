# Pointer or integer, depending on a condition: `-Wconditional-type-mismatch`

One side of `? :` is a pointer, and the other is an integer.

```c
const char *name(int known, const char *text) {
  return known ? text : -1;
}
```

```console
$ v++ -x c -c name.c
name.c:2:16: warning: pointer/integer type mismatch in conditional expression ('const char *' and 'int') [-Wconditional-type-mismatch]
    2 |   return known ? text : -1;
      |                ^ ~~~~   ~~
1 warning generated.
```

The integer becomes an address that nobody owns, and the program crashes when it's used. Return a null pointer, and let the caller check for it:

```c
const char *name(int known, const char *text) {
  return known ? text : 0;
}
```

The constant `0` counts as a null pointer. In C23, you can write `nullptr`.

## Turn it on or off

In C, it's on by default. `-Wno-conditional-type-mismatch` turns it off. In C++, the same code is an error.
