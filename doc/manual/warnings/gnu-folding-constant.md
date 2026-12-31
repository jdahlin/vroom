# Array size that only looks constant: `-Wgnu-folding-constant`

The size of an array comes from something that isn't a constant by the rules of C++. `v++` can work it out anyway, and does.

```cpp
const double scale = 2.5;

int table[(int)(scale * 4)];
```

```console
$ v++ -c table.cpp
table.cpp:3:11: warning: variable length arrays in C++ are a Clang extension [-Wvla-cxx-extension]
    1 | const double scale = 2.5;
      |              - declared here
    2 | 
    3 | int table[(int)(scale * 4)];
      |           ^     - read of non-constexpr variable 'scale' is not allowed in a constant expression
table.cpp:3:17: note: read of non-constexpr variable 'scale' is not allowed in a constant expression
table.cpp:1:14: note: declared here
table.cpp:3:5: warning: variable length array folded to constant array as an extension [-Wgnu-folding-constant]
    3 | int table[(int)(scale * 4)];
      |     ^
2 warnings generated.
```

Making the variable `constexpr` solves it, and both warnings go away:

```cpp
constexpr double scale = 2.5;

int table[(int)(scale * 4)];
```

The first message is the one for [arrays whose size isn't a constant](vla-cxx-extension.md). Here, the second one tells you that the array has an ordinary, fixed size after all.

## Turn it on or off

In C++, it's on by default. `-Wno-gnu-folding-constant` turns it off.
