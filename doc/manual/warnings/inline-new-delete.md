# `inline` on a replaced `new` or `delete`: `-Winline-new-delete`

You've replaced `operator new` or `operator delete` and marked it `inline`. C++ doesn't allow that.

```cpp
#include <cstdlib>

inline void operator delete(void *p) noexcept { std::free(p); }
```

```console
$ v++ -c memory.cpp
memory.cpp:3:1: warning: replacement function 'operator delete' cannot be declared 'inline' [-Winline-new-delete]
    3 | inline void operator delete(void *p) noexcept { std::free(p); }
      | ^
1 warning generated.
```

The replacement has to be one function for the whole program. With `inline`, some parts of the program can end up with yours and others with the original, and then memory from one is freed by the other. Define it once, in a source file:

```cpp
#include <cstdlib>

void operator delete(void *p) noexcept { std::free(p); }
```

## Turn it on or off

In C++, it's on by default. `-Wno-inline-new-delete` turns it off.
