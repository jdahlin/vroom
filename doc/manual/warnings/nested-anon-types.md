# Structure without a name inside a union without a name: `-Wnested-anon-types`

You define a structure inside a union, and neither has a name, so that you can write `value.low` directly. Standard C++ allows that only for the union.

```cpp
struct Value {
  union {
    struct { int low, high; };
    long both;
  };
};
```

```console
$ v++ -pedantic -c value.cpp
value.cpp:3:5: warning: anonymous types declared in an anonymous union are an extension [-Wnested-anon-types]
    3 |     struct { int low, high; };
      |     ^
1 warning generated.
```

Give the structure a name, and write `value.parts.low`:

```cpp
struct Value {
  struct Parts { int low, high; };
  union {
    Parts parts;
    long both;
  };
};
```

GCC, clang, and Microsoft's compiler all accept the short form. Standard C has it too.

## Turn it on or off

In C++, `-pedantic` turns it on, or `-Wnested-anon-types` alone. `-Wno-nested-anon-types` turns it off.
