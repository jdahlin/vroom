# Repeated nullability mark: `-Wnullability`

You've marked a pointer with `_Nonnull`, `_Nullable`, or `_Null_unspecified` more than once.

```cpp
void log(const char *_Nonnull _Nonnull text);
```

```console
$ v++ -c log.cpp
log.cpp:1:31: warning: duplicate nullability specifier '_Nonnull' [-Wnullability]
    1 | void log(const char *_Nonnull _Nonnull text);
      |                               ^
1 warning generated.
```

The second one changes nothing. It's often left over from a macro that already contains the mark:

```cpp
void log(const char *_Nonnull text);
```

## Turn it on or off

In C++, it's on by default. `-Wno-nullability` turns it off. In C, `v++` doesn't give it.
