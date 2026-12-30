# Macro defined twice: `-Wmacro-redefined`

You've defined a macro that already has another value. The new one counts from here on.

```cpp
#define SIZE 100
#define SIZE 200

int table[SIZE];
```

```console
$ v++ -c size.cpp
size.cpp:2:9: warning: 'SIZE' macro redefined [-Wmacro-redefined]
    1 | #define SIZE 100
      |         - previous definition is here
    2 | #define SIZE 200
      |         ^
size.cpp:1:9: note: previous definition is here
1 warning generated.
```

This gets confusing when a header has the first definition, because code before and after then sees different values. Use another name:

```cpp
#define SIZE 100
#define TABLE_SIZE 200

int table[TABLE_SIZE];
```

If you want to replace the value, write `#undef SIZE` first. For a default that others can override, put `#ifndef SIZE` around the definition. Defining a macro again with exactly the same text is fine.

## Turn it on or off

It's on by default in C and C++. `-Wno-macro-redefined` turns it off.
