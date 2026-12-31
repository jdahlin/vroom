# Your own `operator delete` without `noexcept`: `-Wimplicit-exception-spec-mismatch`

You replace `operator delete`, and don't say that it never throws an exception.

```cpp
void give_back(void *memory);

void operator delete(void *memory) { give_back(memory); }
```

```console
$ v++ -c delete.cpp
delete.cpp:3:6: warning: function previously declared with an explicit exception specification redeclared with an implicit exception specification [-Wimplicit-exception-spec-mismatch]
    3 | void operator delete(void *memory) { give_back(memory); }
      |      ^
1 warning generated.
```

The compiler has declared it already, with `noexcept`. Write the same:

```cpp
void give_back(void *memory);

void operator delete(void *memory) noexcept { give_back(memory); }
```

## Turn it on or off

In C++, it's on by default. `-Wno-implicit-exception-spec-mismatch` turns it off.
