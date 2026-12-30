# `constinit` missing on the definition: `-Wmissing-constinit`

You've declared a variable with `constinit` and then defined it without.

```cpp
extern constinit int table_size;
int table_size = 256;
```

```console
$ v++ -c table.cpp
table.cpp:2:5: warning: 'constinit' specifier missing on initializing declaration of 'table_size' [-Wmissing-constinit]
    1 | extern constinit int table_size;
      |                      - variable declared constinit here
    2 | int table_size = 256;
      |     ^
table.cpp:1:22: note: variable declared constinit here
1 warning generated.
```

`constinit` promises that the variable has its value before any code runs. Repeat it, and the compiler checks the promise where the value is:

```cpp
extern constinit int table_size;
constinit int table_size = 256;
```

## Turn it on or off

In C++, it's on by default. `-Wno-missing-constinit` turns it off.
