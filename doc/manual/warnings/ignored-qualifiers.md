# `_Atomic` and `enum` in the wrong place: `-Wignored-qualifiers`

You've put `_Atomic` where it can't work, on a union without a name.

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

Three related mistakes with enumerations are errors:

| Name | Reports |
| --- | --- |
| `-Wunderlying-atomic-qualifier-ignored` | `enum E : _Atomic(int)` in C++, because an enumeration is never atomic |
| `-Welaborated-enum-class` | `enum class E e;`, where only `enum E e;` is right |
| `-Welaborated-enum-base` | `enum E : int *p;` in C, which declares the enumeration and a variable at once |

## Turn it on or off

In C++, it's on by default. `-Wno-ignored-qualifiers` turns it off. In C, `v++` doesn't give it.
