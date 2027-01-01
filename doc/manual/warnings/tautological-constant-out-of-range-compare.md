# Comparison with a number that the type can't hold: `-Wtautological-constant-out-of-range-compare`

You compare a variable with a number outside its type's range, so the answer is always the same.

```c
int next_byte(void);

int at_end(void) {
  unsigned char c = next_byte();
  return c == -1;
}
```

```console
$ v++ -x c -c read.c
read.c:5:12: warning: result of comparison of constant -1 with expression of type 'unsigned char' is always false [-Wtautological-constant-out-of-range-compare]
    5 |   return c == -1;
      |          ~ ^  ~~
      = help: 'unsigned char' holds 0 to 255
1 warning generated.
```

An `unsigned char` is never negative, so this never sees the end of the input. Keep the value in the type that the function returns:

```c
int next_byte(void);

int at_end(void) {
  int c = next_byte();
  return c == -1;
}
```

`getchar` works like `next_byte` here, and this is a common mistake with it.

## Turn it on or off

In C, it's on by default. `-Wno-tautological-constant-out-of-range-compare` turns it off. In C++, `v++` doesn't give it yet.
