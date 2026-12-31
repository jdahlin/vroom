# Members named in the wrong order: `-Wreorder-init-list`

You've named the members in another order than the structure has them.

```cpp
struct Size { int width, height; };

Size size = {.height = 600, .width = 800};
```

```console
$ v++ -c window.cpp
window.cpp:3:29: warning: ISO C++ requires field designators to be specified in declaration order; field 'height' will be initialized after field 'width' [-Wreorder-init-list]
    3 | Size size = {.height = 600, .width = 800};
      |                        -    ^
      |                        |
      |                        previous initialization for field 'height' is here
window.cpp:3:24: note: previous initialization for field 'height' is here
1 warning generated.
```

C allows any order, but C++20 requires the structure's own, and other compilers refuse this. Members are always initialized in the order of the structure, which matters if a value calls a function. Swap them:

```cpp
struct Size { int width, height; };

Size size = {.width = 800, .height = 600};
```

## Turn it on or off

In C++, it's on by default. `-Wno-reorder-init-list` turns it off.
