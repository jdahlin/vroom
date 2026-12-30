# Missing space after a text: `-Wreserved-user-defined-literal`

You've written a macro right after a text, without a space. Since C++11, the name there means something else.

```cpp
#include <cstdio>
#define UNIT " bytes"

void show() { std::puts("4096"UNIT); }
```

```console
$ v++ -c size.cpp
size.cpp:4:31: error: invalid suffix on literal; C++11 requires a space between literal and identifier [-Wreserved-user-defined-literal]
    4 | void show() { std::puts("4096"UNIT); }
      |                               ^
1 error generated.
```

C++ reads `"4096"UNIT` as one text with the suffix `UNIT`. Add a space:

```cpp
#include <cstdio>
#define UNIT " bytes"

void show() { std::puts("4096" UNIT); }
```

You see this most in older code that prints with `"%"PRId64`.

## Turn it on or off

In C++, it's an error by default. `-Wno-error=reserved-user-defined-literal` makes it a warning. `-Wno-reserved-user-defined-literal` accepts the code without a word.
