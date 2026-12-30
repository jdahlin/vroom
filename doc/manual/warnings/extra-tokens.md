# Text after a directive: `-Wextra-tokens`

You've written something after a preprocessor directive that doesn't belong there. It's ignored.

```cpp
#ifdef DEBUG
int log_level = 3;
#endif DEBUG
```

```console
$ v++ -c config.cpp
config.cpp:3:8: warning: extra tokens at end of #endif directive [-Wextra-tokens]
    3 | #endif DEBUG
      |        ^
      |        //
1 warning generated.
```

People do this to show which `#ifdef` ends. Make it a comment:

```cpp
#ifdef DEBUG
int log_level = 3;
#endif  // DEBUG
```

After `#ifdef A B` or `#include <a.h> <b.h>`, the extra part may be a mistake that changes what you compile. `#ifdef` tests one name, so use `#if defined(A) && defined(B)`.

## Turn it on or off

It's on by default in C and C++. `-Wno-extra-tokens` turns it off.
