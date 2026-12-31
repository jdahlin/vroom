# Member given two values: `-Winitializer-overrides`

You've given the same member a value twice. The last one wins.

```cpp
struct Options { int depth, width; };

Options options = {.depth = 3, .width = 80, .width = 120};
```

```console
$ v++ -c options.cpp
options.cpp:3:45: warning: initializer overrides prior initialization of this subobject [-Winitializer-overrides]
    3 | Options options = {.depth = 3, .width = 80, .width = 120};
      |                                         -   ^
      |                                         |
      |                                         previous initialization is here
options.cpp:3:41: note: previous initialization is here
1 warning generated.
```

It's usually a copied line where the name wasn't changed. Keep one:

```cpp
struct Options { int depth, width; };

Options options = {.depth = 3, .width = 120};
```

If the first value calls a function, don't count on the call. It may never happen.

## Turn it on or off

In C++, it's on by default. `-Wno-initializer-overrides` turns it off. In C, `v++` doesn't give it.
