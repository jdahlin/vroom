# `static` on a specialization: `-Wexplicit-specialization-storage-class`

You've put `static` on a specialization of a template.

```cpp
template <class T> void reset(T &value) { value = T(); }

template <> static void reset(int &value) { value = -1; }
```

```console
$ v++ -c reset.cpp
reset.cpp:3:13: warning: explicit specialization cannot have a storage class [-Wexplicit-specialization-storage-class]
    3 | template <> static void reset(int &value) { value = -1; }
      |             ^
1 warning generated.
```

The specialization gets that from the template. Remove the word:

```cpp
template <class T> void reset(T &value) { value = T(); }

template <> void reset(int &value) { value = -1; }
```

For an explicit instantiation, as in `inline template void reset<int>(int &);`, the name is [`-Wstatic-inline-explicit-instantiation`](static-inline-explicit-instantiation.md).

An explicit specialization in a header does need `inline`, or each file that includes it defines it again. `v++` accepts `inline` there without a warning.

## Turn it on or off

In C++, it's on by default. `-Wno-explicit-specialization-storage-class` turns it off.
