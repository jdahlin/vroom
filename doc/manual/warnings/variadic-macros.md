# GNU macro with a named list: `-Wvariadic-macros`

You've given a name to the variable arguments of a macro. That's GCC's way to write it, from before the standard had one.

```cpp
#include <cstdio>
#define LOG(args...) std::printf(args)

void start() { LOG("started\n"); }
```

```console
$ v++ -pedantic -c log.cpp
log.cpp:2:17: warning: named variadic macros are a GNU extension [-Wvariadic-macros]
    2 | #define LOG(args...) std::printf(args)
      |                 ^
1 warning generated.
```

The standard way uses `...` and `__VA_ARGS__`:

```cpp
#include <cstdio>
#define LOG(...) std::printf(__VA_ARGS__)

void start() { LOG("started\n"); }
```

## Turn it on or off

`-pedantic` turns it on, in C and C++. `-Wno-variadic-macros` turns it off.
