# `static` or `inline` on an instantiation: `-Wstatic-inline-explicit-instantiation`

You ask for a copy of a template with a certain type, and put `static` or `inline` first.

```cpp
template <class T> void reset(T &value) { value = T(); }

inline template void reset<int>(int &);
```

```console
$ v++ -c reset.cpp
reset.cpp:3:1: warning: ignoring 'inline' keyword on explicit template instantiation [-Wstatic-inline-explicit-instantiation]
    3 | inline template void reset<int>(int &);
      | ^
1 warning generated.
```

The copy gets that from the template, so the word is ignored. Remove it:

```cpp
template <class T> void reset(T &value) { value = T(); }

template void reset<int>(int &);
```

[`-Wexplicit-specialization-storage-class`](explicit-specialization-storage-class.md) is the one for `template <> static`.

## Turn it on or off

In C++, it's on by default. `-Wno-static-inline-explicit-instantiation` turns it off.
