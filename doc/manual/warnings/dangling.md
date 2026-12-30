# Reference to a temporary object: `-Wdangling`

You keep a pointer or reference to a temporary object, and the object is destroyed at the end of the line.

```cpp
struct Path {
  char text[64];
  const char *c_str() const [[clang::lifetimebound]] { return text; }
};

Path current();

char first() {
  const char *p = current().c_str();
  return p[0];
}
```

```console
$ v++ -c path.cpp
path.cpp:9:19: warning: temporary whose address is used as value of local variable 'p' will be destroyed at the end of the full-expression [-Wdangling]
    9 |   const char *p = current().c_str();
      |                   ^
1 warning generated.
```

`current()` returns a `Path` that nobody holds on to, so `p` points at nothing on the next line. Give the object a name, and it lives as long as you need it:

```cpp
struct Path {
  char text[64];
  const char *c_str() const [[clang::lifetimebound]] { return text; }
};

Path current();

char first() {
  Path path = current();
  return path.c_str()[0];
}
```

The compiler knows that the pointer belongs to the object because of `[[clang::lifetimebound]]`. Add it to your own functions that return a part of the object.

## What it doesn't find

`v++` doesn't warn about the standard library's own types yet. The mistake in `std::string_view v = make_string();` is the same, and clang finds it, but `v++` says nothing.

## Turn it on or off

In C++, it's on by default. `-Wno-dangling` turns it off.
