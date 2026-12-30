# C-style initialization in C++: `-Wc99-designator`

You've used a way to name elements or members that C has and C++ doesn't.

```cpp
int weights[4] = {[2] = 5};
```

```console
$ v++ -c colors.cpp
colors.cpp:1:20: warning: array designators are a C99 extension [-Wc99-designator]
    1 | int weights[4] = {[2] = 5};
      |                    ^
1 warning generated.
```

`v++` accepts it, as do clang and partly GCC, but other compilers don't. Write all the values, or set the one you need in code:

```cpp
int weights[4] = {0, 0, 5};
```

You also get this if you name some members and not others, as in `{.x = 1, 2}`, and for nested names such as `.position.x = 1`. Name them all, and use inner braces: `.position = {.x = 1}`.

## Turn it on or off

In C++, it's on by default. `-Wno-c99-designator` turns it off.
