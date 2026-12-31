# Returning the address of a local variable: `-Wreturn-stack-address`

You return a pointer or a reference to a local variable. The variable is gone when the function returns, so the caller gets an address that something else can reuse.

```cpp
const char *name(int id) {
  char text[16] = "user";
  text[4] = '0' + id;
  return text;
}
```

```console
$ v++ -c name.cpp
name.cpp:4:10: warning: address of stack memory associated with local variable 'text' returned [-Wreturn-stack-address]
    4 |   return text;
      |          ^
1 warning generated.
```

Return the value itself. In C++, a class that owns its memory makes that easy:

```cpp
#include <string>

std::string name(int id) {
  return "user" + std::to_string(id);
}
```

In C, let the caller pass the buffer. A `static` variable also survives the `return`, but every call then shares it, and two threads can overwrite each other's result.

The compiler finds only the direct cases. If you store the address in a structure and return that, you're on your own.

## Turn it on or off

It's on by default in C and C++. `-Wno-return-stack-address` turns it off.
