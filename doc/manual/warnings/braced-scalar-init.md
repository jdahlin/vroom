# Braces around a single value: `-Wbraced-scalar-init`

You've put braces around a value that's a plain number or pointer.

```cpp
struct Range { int from, to; };

Range range = {{1}, {9}};
```

```console
$ v++ -c range.cpp
range.cpp:3:16: warning: braces around scalar initializer [-Wbraced-scalar-init]
    3 | Range range = {{1}, {9}};
      |                ^
range.cpp:3:21: warning: braces around scalar initializer [-Wbraced-scalar-init]
    3 | Range range = {{1}, {9}};
      |                     ^
2 warnings generated.
```

It works, but it suggests an array or structure where there's none. Perhaps you have the wrong type in mind. If not, remove the inner braces:

```cpp
struct Range { int from, to; };

Range range = {1, 9};
```

With two or more pairs around one value, the name is `-Wmany-braces-around-scalar-init`.

## Turn it on or off

In C++, it's on by default. `-Wno-braced-scalar-init` turns it off. In C, `v++` doesn't give it.
