# `!=` made from an unusual `==`: `-Wrewrite-not-bool`

C++20 can make `a != b` from your `==`, but only if that returns `bool`. Yours returns something else.

```cpp
struct Version {
  int number;
  int operator==(const Version &other) const { return number == other.number; }
};

bool changed(Version a, Version b) { return a != b; }
```

```console
$ v++ -c version.cpp
version.cpp:6:47: warning: ISO C++20 requires return type of selected 'operator==' function for rewritten '!=' comparison to be 'bool', not 'int' [-Wrewrite-not-bool]
    3 |   int operator==(const Version &other) const { return number == other.number; }
      |       - declared here
  ...
    6 | bool changed(Version a, Version b) { return a != b; }
      |                                               ^
version.cpp:3:7: note: declared here
1 warning generated.
```

Return `bool`:

```cpp
struct Version {
  int number;
  bool operator==(const Version &other) const { return number == other.number; }
};

bool changed(Version a, Version b) { return a != b; }
```

If your operator returns another type on purpose, as in libraries that build expressions, define `!=` as well.

## Turn it on or off

In C++, it's on by default. `-Wno-rewrite-not-bool` turns it off.
