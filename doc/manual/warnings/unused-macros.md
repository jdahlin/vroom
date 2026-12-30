# Macro never used: `-Wunused-macros`

You've defined a macro in a source file and never used it.

```cpp
#define BUFFER_SIZE 4096
#define LINE_SIZE 80

char buffer[BUFFER_SIZE];
```

```console
$ v++ -Wunused-macros -c buffer.cpp
buffer.cpp:2:9: warning: macro is not used [-Wunused-macros]
    2 | #define LINE_SIZE 80
      |         ^
1 warning generated.
```

Macros in headers don't count, because other files may use those. In a source file, delete what you don't need:

```cpp
#define BUFFER_SIZE 4096

char buffer[BUFFER_SIZE];
```

A macro that you define for a header to read, such as `_GNU_SOURCE`, can also be reported. That's one reason that the warning is off by default, and why it works best as an occasional check.

## Turn it on or off

It's off by default in C and C++, and `-Wall` doesn't include it. `-Wunused-macros` turns it on. `-Wno-unused-macros` turns it off.
