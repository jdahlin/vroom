# Null passed where it isn't allowed: `-Wnonnull`

You pass a null pointer to a function that says it doesn't accept one.

```cpp
[[gnu::nonnull]] void copy(char *to, const char *from);

void clear(char *text) { copy(text, nullptr); }
```

```console
$ v++ -c copy.cpp
copy.cpp:3:44: warning: null passed to a callee that requires a non-null argument [-Wnonnull]
    3 | void clear(char *text) { copy(text, nullptr); }
      |                                            ^
1 warning generated.
```

The function has no reason to check, and the optimizer may remove a check that's there. Pass something real:

```cpp
[[gnu::nonnull]] void copy(char *to, const char *from);

void clear(char *text) { copy(text, ""); }
```

You only get the warning for a null that you've written in the call, and not for a variable that's null when the program runs.

## Turn it on or off

It's on by default in C and C++. `-Wno-nonnull` turns it off.
