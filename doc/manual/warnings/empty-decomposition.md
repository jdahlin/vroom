# Structured binding without names: `-Wempty-decomposition`

You take an object apart into variables, with `auto [...]`, and name none.

```cpp
struct Nothing {};

void f(Nothing n) { auto [] = n; }
```

```console
$ v++ -c empty.cpp
empty.cpp:3:27: warning: ISO C++17 does not allow a structured binding group to be empty [-Wempty-decomposition]
    3 | void f(Nothing n) { auto [] = n; }
      |                           ^
1 warning generated.
```

The line has no effect. Remove it:

```cpp
struct Nothing {};

void f(Nothing) {}
```

It can happen in generated code, for a structure without members. C++17 doesn't allow it, and clang and `v++` do.

## Turn it on or off

In C++, it's on by default. `-Wno-empty-decomposition` turns it off.
