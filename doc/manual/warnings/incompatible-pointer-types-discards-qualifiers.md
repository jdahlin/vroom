# `const` lost on the way: `-Wincompatible-pointer-types-discards-qualifiers`

You pass a pointer to `const` data to something that's allowed to change the data.

```c
int length(char *text);

int size(const char *name) { return length(name); }
```

```console
$ v++ -x c -c print.c
print.c:3:44: warning: passing 'const char *' to parameter of type 'char *' discards qualifiers [-Wincompatible-pointer-types-discards-qualifiers]
    1 | int length(char *text);
      |                  - passing argument to parameter 'text' here
    2 | 
    3 | int size(const char *name) { return length(name); }
      |                                            ^~~~
print.c:1:18: note: passing argument to parameter 'text' here
1 warning generated.
```

If the function only reads, say so in its declaration:

```c
int length(const char *text);

int size(const char *name) { return length(name); }
```

If it does write, give it a copy. Writing to a text from the source, such as `"name"`, crashes on most systems.

## Turn it on or off

In C, it's on by default. `-Wno-incompatible-pointer-types-discards-qualifiers` turns it off. In C++, the same code is an error.
