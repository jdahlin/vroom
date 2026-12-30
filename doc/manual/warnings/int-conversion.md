# Mixing pointers and integers: `-Wint-conversion`

You use an integer as a pointer, or a pointer as an integer.

```c
int length(const char *text);

int count(char first) { return length(first); }
```

```console
$ v++ -x c -c length.c
length.c:3:39: error: incompatible integer to pointer conversion passing 'char' to parameter of type 'const char *'; take the address with & [-Wint-conversion]
    1 | int length(const char *text);
      |                        - passing argument to parameter 'text' here
    2 | 
    3 | int count(char first) { return length(first); }
      |                                       ^~~~~
      |                                       &
length.c:1:24: note: passing argument to parameter 'text' here
1 error generated.
```

The function wants the address of some text and gets a character code. Pass the text:

```c
int length(const char *text);

int count(const char *text) { return length(text); }
```

The other direction is often a forgotten `*`, where you wanted the value and used its address. The message suggests that when it fits.

If you do need the number, for example to print an address, cast to `uintptr_t` from `<stdint.h>`.

`-Wint-conversion` is an error. `-Wconditional-type-mismatch` is its relative for `c ? pointer : integer`, and only a warning.

## Turn it on or off

In C, it's an error by default. `-Wno-error=int-conversion` makes it a warning. `-Wno-int-conversion` accepts the code without a word.
