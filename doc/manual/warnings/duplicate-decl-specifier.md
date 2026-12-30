# Repeated word in a declaration: `-Wduplicate-decl-specifier`

You've written the same word twice in a declaration.

```cpp
const const int limit = 10;
```

```console
$ v++ -c limit.cpp
limit.cpp:1:7: warning: duplicate 'const' declaration specifier [-Wduplicate-decl-specifier]
    1 | const const int limit = 10;
      |       ^
1 warning generated.
```

The second one has no effect. Perhaps you meant to put one after the `*`, to make a pointer constant and not only what it points to. If not, remove it:

```cpp
const int limit = 10;
```

## Turn it on or off

In C++, it's on by default. `-Wno-duplicate-decl-specifier` turns it off. In C, `v++` doesn't give it.
