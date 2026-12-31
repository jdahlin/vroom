# `inline` function without a body: `-Wundefined-inline`

You call an `inline` function that has no body in this file.

```cpp
inline int area(int side);

int total(int side) { return 2 * area(side); }
```

```console
$ v++ -c area.cpp
area.cpp:1:12: warning: inline function 'area' is not defined [-Wundefined-inline]
    1 | inline int area(int side);
      |            ^
    2 | 
    3 | int total(int side) { return 2 * area(side); }
      |                                  - used here
area.cpp:3:34: note: used here
1 warning generated.
```

Every file that uses an `inline` function needs its body, or the program doesn't link. Put the body in the header:

```cpp
inline int area(int side) { return side * side; }

int total(int side) { return 2 * area(side); }
```

For a `static` function, the name is [`-Wundefined-internal`](undefined-internal.md).

## Turn it on or off

In C++, it's on by default. `-Wno-undefined-inline` turns it off. In C, `v++` doesn't give it.
