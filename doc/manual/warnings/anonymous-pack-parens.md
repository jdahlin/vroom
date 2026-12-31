# Parameter pack in parentheses without a name: `-Wanonymous-pack-parens`

You declare a function that takes any number of references or pointers, with parentheses around `...` and no name.

```cpp
template <class... T> void reset(T (&...));
```

```console
$ v++ -c call.cpp
call.cpp:1:38: warning: ISO C++11 requires a parenthesized pack declaration to have a name [-Wanonymous-pack-parens]
    1 | template <class... T> void reset(T (&...));
      |                                      ^
1 warning generated.
```

Standard C++ wants a name there, or no parentheses:

```cpp
template <class... T> void reset(T &...);
```

You often need the parentheses for references to arrays, as in `T (&...rows)[3]`.

## Turn it on or off

In C++, it's on by default. `-Wno-anonymous-pack-parens` turns it off.
