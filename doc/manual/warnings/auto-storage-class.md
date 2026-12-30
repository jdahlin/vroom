# Old meaning of `auto`: `-Wauto-storage-class`

You've written `auto` together with a type. It meant "local variable" in C and early C++, and has had another meaning since C++11.

```cpp
int count() {
  auto int n = 0;
  return n;
}
```

```console
$ v++ -c count.cpp
count.cpp:2:3: warning: 'auto' storage class specifier is not permitted in C++11, and will not be supported in future releases [-Wauto-storage-class]
    2 |   auto int n = 0;
      |   ^
1 warning generated.
```

Keep one of the two:

```cpp
int count() {
  int n = 0;
  return n;
}
```

## Turn it on or off

In C++, it's on by default. `-Wno-auto-storage-class` turns it off.
