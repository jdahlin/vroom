# Language standard: `-std`

`-std` chooses which edition of C or C++ your code is written in. The edition decides which features you can use, and the standard library looks at it to decide what its headers offer.

```sh
v++ -std=c++23 main.cpp -o main
```

Without the option you get C++20, or C17 for C.

Here's a program that needs C++23, because that's when `<print>` arrived:

```cpp
#include <print>

int main() {
  std::println("Hello from v++");
}
```

It compiles with `-std=c++23`. With the default, the header is there but `std::println` isn't, and you get an error about a name that doesn't exist. When that happens with something you know is in the library, check the edition first.

## Names of the editions

For C++, use `c++11`, `c++14`, `c++17`, `c++20`, `c++23`, or `c++26`. For C, use `c89`, `c99`, `c11`, `c17`, or `c23`.

Each has a `gnu` form, such as `gnu++20`, which is what you get by default. It also defines a few traditional macros, such as `linux`. If your code uses `linux` as an ordinary name, choose the `c++` form.

## Limits

Accepting an edition doesn't mean that every feature in it works. `import std` is missing in C++23, for example. [Language standards](../language-standards.md) lists what works in each one.
