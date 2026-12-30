# Mathematical symbol in a name: `-Wmathematical-notation-identifier-extension`

You've used a mathematical symbol in a name. The standard allows letters from all languages, but not these.

```cpp
double ∂t = 0.01;
```

```console
$ v++ -c heat.cpp
heat.cpp:1:8: warning: mathematical notation character <U+2202> in an identifier is a Clang extension [-Wmathematical-notation-identifier-extension]
    1 | double ∂t = 0.01;
      |        ^
1 warning generated.
```

clang and `v++` accept them, and other compilers may not. Greek letters are ordinary letters, so `Δt` is fine:

```cpp
double Δt = 0.01;
```

## Turn it on or off

In C++, it's on by default. `-Wno-mathematical-notation-identifier-extension` turns it off. In C, `v++` doesn't give it.
