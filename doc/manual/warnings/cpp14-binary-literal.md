# Binary number before C++14: `-Wc++14-binary-literal`

You've written a number in binary, and compile for C++11, which doesn't have that.

```cpp
unsigned mask = 0b1010;
```

```console
$ v++ -std=c++11 -pedantic -c mask.cpp
mask.cpp:1:17: warning: binary integer literals are a C++14 extension [-Wc++14-binary-literal]
    1 | unsigned mask = 0b1010;
      |                 ^
1 warning generated.
```

Compile for C++14 or later, or use a hexadecimal number:

```cpp
unsigned mask = 0xa;
```

## Turn it on or off

In C++, `-pedantic` turns it on, or `-Wc++14-binary-literal` alone. `-Wno-c++14-binary-literal` turns it off.
