# `_Atomic` on a union without a name: `-Wignored-qualifiers`

You've put `_Atomic` on a union that has no name.

```cpp
struct Cell {
  _Atomic union { int number; float fraction; };
};
```

```console
$ v++ -c cell.cpp
cell.cpp:2:11: warning: anonymous union cannot be '_Atomic' [-Wignored-qualifiers]
    2 |   _Atomic union { int number; float fraction; };
      |           ^
1 warning generated.
```

The word is ignored, so the members aren't atomic. Put it on a member of its own type:

```cpp
struct Cell {
  _Atomic(int) number;
};
```

## Turn it on or off

In C++, it's on by default. `-Wno-ignored-qualifiers` turns it off. In C, `v++` doesn't give it.
