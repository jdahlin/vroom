# Integer constant only fits an unsigned type: `-Wimplicitly-unsigned-literal`

An integer constant without a suffix is signed. Yours is too large for the largest signed type, so `v++` treats it as unsigned.

```cpp
unsigned long mask = 18446744073709551615;
```

```console
$ v++ -c mask.cpp
mask.cpp:1:22: warning: integer literal is too large to be represented in a signed integer type, interpreting as unsigned [-Wimplicitly-unsigned-literal]
    1 | unsigned long mask = 18446744073709551615;
      |                      ^
1 warning generated.
```

Other compilers can refuse the constant. Say that it's unsigned:

```cpp
unsigned long mask = 18446744073709551615u;
```

A hexadecimal constant such as `0xffffffffffffffff` doesn't need the suffix. It becomes unsigned by itself when it's large.

## Turn it on or off

In C++, it's on by default. `-Wno-implicitly-unsigned-literal` turns it off. In C, `v++` doesn't give it.
