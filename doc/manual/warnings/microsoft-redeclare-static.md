# `static` on the second declaration only: `-Wmicrosoft-redeclare-static`

You declare a function without `static`, and later with it. Microsoft's compiler makes the function `static`. In standard C++, it's an error.

```cpp
int area(int side);

int total(int side) { return 2 * area(side); }

static int area(int side) { return side * side; }
```

```console
$ v++ --target=x86_64-pc-windows-msvc -pedantic -c area.cpp
area.cpp:5:12: warning: redeclaring non-static 'area' as static is a Microsoft extension [-Wmicrosoft-redeclare-static]
    5 | static int area(int side) { return side * side; }
      |            ^
1 warning generated.
```

Say the same thing both times:

```cpp
static int area(int side);

int total(int side) { return 2 * area(side); }

static int area(int side) { return side * side; }
```

If another file calls the function, remove `static` instead.

## Turn it on or off

In C++ for Windows, `-pedantic` turns it on, or `-Wmicrosoft-redeclare-static` alone. `-Wno-microsoft-redeclare-static` turns it off.
