# `defined` hidden in a macro: `-Wexpansion-to-defined`

You've put `defined` in a macro and used the macro in `#if`. Compilers don't agree on what that means.

```cpp
#define ON_LINUX defined(__linux__)

#if ON_LINUX
int file;
#endif
```

```console
$ v++ -c linux.cpp
linux.cpp:3:5: warning: macro expansion producing 'defined' has undefined behavior [-Wexpansion-to-defined]
    3 | #if ON_LINUX
      |     ^~~~~~~~
linux.cpp:1:18: note: expanded from macro 'ON_LINUX'
    1 | #define ON_LINUX defined(__linux__)
      |                  ^
1 warning generated.
```

`v++`, clang, and GCC do what you expect, but others may not. Test once, and define a number:

```cpp
#if defined(__linux__)
#define ON_LINUX 1
#else
#define ON_LINUX 0
#endif

#if ON_LINUX
int file;
#endif
```

## Turn it on or off

It's on by default in C and C++. `-Wno-expansion-to-defined` turns it off.
