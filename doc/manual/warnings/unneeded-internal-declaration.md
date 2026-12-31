# Function mentioned but never called: `-Wunneeded-internal-declaration`

You have a `static` function whose name is used, but not in a way that ever runs it.

```c
static int length(const char *text) { return text[0] != 0; }

unsigned long size = sizeof(length(""));
```

```console
$ v++ -x c -Wall -c text.c
text.c:1:12: warning: function 'length' is not needed and will not be emitted [-Wunneeded-internal-declaration]
    1 | static int length(const char *text) { return text[0] != 0; }
      |            ^~~~~~
1 warning generated.
```

`sizeof` only looks at the type that the function returns, so there's no code for the function in the object file. Remove it if nothing else needs it:

```c
unsigned long size = sizeof(int);
```

For a function that isn't mentioned at all, the name is [`-Wunused-function`](unused-function.md).

## Turn it on or off

In C, `-Wall` turns it on, or `-Wunneeded-internal-declaration` alone. `-Wno-unneeded-internal-declaration` turns it off. In C++, `v++` doesn't give it yet.
