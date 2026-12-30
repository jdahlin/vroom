# Signed and unsigned pointers mixed: `-Wpointer-sign`

You mix pointers to a signed type and to its unsigned counterpart.

```c
void read_count(unsigned *count);

int count(void) {
  int n;
  read_count(&n);
  return n;
}
```

```console
$ v++ -x c -c scan.c
scan.c:5:14: warning: passing 'int *' to parameter of type 'unsigned int *' converts between pointers to integer types with different sign [-Wpointer-sign]
    1 | void read_count(unsigned *count);
      |                           - passing argument to parameter 'count' here
  ...
    5 |   read_count(&n);
      |              ^~
scan.c:1:27: note: passing argument to parameter 'count' here
1 warning generated.
```

Both have the same size, so the program doesn't break at once. But a value that's large in one is negative in the other. Use the type that the function asks for:

```c
void read_count(unsigned *count);

unsigned count(void) {
  unsigned n;
  read_count(&n);
  return n;
}
```

You see this most with `char *` and `unsigned char *` in code that handles bytes. When the signs don't matter there, projects often use `-Wno-pointer-sign`.

In C++, mixing them is an error.

## Turn it on or off

In C, it's on by default. `-Wno-pointer-sign` turns it off.
