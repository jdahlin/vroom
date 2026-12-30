# Function that shouldn't return: `-Winvalid-noreturn`

You've said that a function never returns, but there's a way for it to do so.

```c
void print_error(const char *text);

_Noreturn void fail(const char *text) {
  print_error(text);
}
```

```console
$ v++ -x c -c fail.c
fail.c:5:1: warning: function declared 'noreturn' should not return [-Winvalid-noreturn]
    5 | }
      | ^
1 warning generated.
```

The compiler believes the promise and leaves out what comes after each call. If the function returns, the program runs into whatever code is next. End it with something that really stops:

```c
#include <stdlib.h>

void print_error(const char *text);

_Noreturn void fail(const char *text) {
  print_error(text);
  exit(1);
}
```

An endless loop is also fine. If the function should be able to return, remove `_Noreturn`.

## Turn it on or off

In C, it's on by default. `-Wno-invalid-noreturn` turns it off. In C++, `v++` doesn't give it yet.
