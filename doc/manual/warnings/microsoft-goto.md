# `goto` past a variable: `-Wmicrosoft-goto`

You jump over the line that gives a variable its first value. Standard C++ doesn't allow that, and Microsoft's compiler does.

```cpp
int open_file(const char *);

int load(const char *name) {
  if (!name)
    goto failed;
  int file = open_file(name);
  return file;
failed:
  return -1;
}
```

```console
$ v++ -fms-compatibility -c open.cpp
open.cpp:5:5: warning: jump from this goto statement to its label is a Microsoft extension [-Wmicrosoft-goto]
    5 |     goto failed;
      |     ^
    6 |   int file = open_file(name);
      |       - jump bypasses variable initialization
open.cpp:6:7: note: jump bypasses variable initialization
1 warning generated.
```

The variable exists after the label, but nothing has set it. Leave the function directly:

```cpp
int open_file(const char *);

int load(const char *name) {
  if (!name)
    return -1;
  int file = open_file(name);
  return file;
}
```

You can also declare the variable before the `goto`, or in a block of its own. Without Microsoft's rules, the jump is an error.

## Turn it on or off

In C++, it's on by default. `-Wno-microsoft-goto` turns it off. It's only given when you compile for Windows with Microsoft's rules, or with [`-fms-compatibility`](../options/ms-extensions.md).
