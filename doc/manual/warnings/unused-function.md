# Function never used: `-Wunused-function`

You've written a `static` function that nothing in the file calls. No other file can call it either, so it's dead code.

```c
static int is_blank(char c) { return c == ' ' || c == '\t'; }

int skip_blanks(const char *s) {
  int n = 0;
  while (s[n] == ' ')
    n++;
  return n;
}
```

```console
$ v++ -x c -Wall -c text.c
text.c:1:12: warning: unused function 'is_blank' [-Wunused-function]
    1 | static int is_blank(char c) { return c == ' ' || c == '\t'; }
      |            ^~~~~~~~
1 warning generated.
```

Either the function should be used, as in this case, or you can delete it:

```c
static int is_blank(char c) { return c == ' ' || c == '\t'; }

int skip_blanks(const char *s) {
  int n = 0;
  while (is_blank(s[n]))
    n++;
  return n;
}
```

If you only call it under some `#if`, put the function under the same one, or mark it `__attribute__((unused))`.

`-Wunneeded-internal-declaration` is the same warning for a function that's mentioned but never runs, for example only inside `sizeof`.

## Turn it on or off

In C, `-Wall` turns it on, or `-Wunused-function` alone. `-Wno-unused-function` turns it off. In C++, `v++` doesn't give it yet.
