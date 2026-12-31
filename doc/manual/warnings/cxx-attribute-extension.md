# Attribute on a `using` declaration: `-Wcxx-attribute-extension`

You've put an attribute on a `using` declaration. The standard has no place for one there.

```cpp
namespace files { void open(); }

[[deprecated]] using files::open;
```

```console
$ v++ -c using.cpp
using.cpp:3:1: warning: ISO C++ does not allow an attribute list to appear here [-Wcxx-attribute-extension]
    3 | [[deprecated]] using files::open;
      | ^
1 warning generated.
```

The attribute has no effect. Put it on the function itself, or leave it out:

```cpp
namespace files { void open(); }

using files::open;
```

## Turn it on or off

In C++, it's on by default. `-Wno-cxx-attribute-extension` turns it off.
