# Enumeration too large: `-Wenum-too-large`

The values of your enumeration don't fit in any one integer type.

```cpp
enum Limit { none = -1, everything = 18446744073709551615u };
```

```console
$ v++ -c limits.cpp
limits.cpp:1:6: warning: enumeration values exceed range of largest integer [-Wenum-too-large]
    1 | enum Limit { none = -1, everything = 18446744073709551615u };
      |      ^
1 warning generated.
```

All values of an enumeration share a type. Here one is negative, and the other is so large that only an unsigned type can hold it. Pick another value for one of them:

```cpp
enum Limit : unsigned long { none = 0, everything = 18446744073709551615u };
```

You also get this when a value without a number comes after the largest one possible, since the next one would be too large.

## Turn it on or off

In C++, it's on by default. `-Wno-enum-too-large` turns it off. In C, `v++` doesn't give it.
