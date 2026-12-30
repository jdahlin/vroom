# `constexpr` function that never can be: `-Winvalid-constexpr`

You've marked a function `constexpr`, but it can't run while compiling, whatever you pass to it.

```cpp
int read_clock();

constexpr int seed() { return read_clock() * 31; }
```

```console
$ v++ -std=c++20 -c seed.cpp
seed.cpp:3:15: error: constexpr function never produces a constant expression [dcl.constexpr]
    1 | int read_clock();
      |     - declared here
    2 | 
    3 | constexpr int seed() { return read_clock() * 31; }
      |               ^               - non-constexpr function 'read_clock' cannot be used in a constant expression
seed.cpp:3:31: note: non-constexpr function 'read_clock' cannot be used in a constant expression
seed.cpp:1:5: note: declared here
1 error generated.
```

`read_clock` isn't `constexpr`, and `seed` always calls it. Remove the word, or make the other function `constexpr` too:

```cpp
int read_clock();

int seed() { return read_clock() * 31; }
```

C++23 allows such a function, and `v++` gives no error there. You only get one if you use it where a constant is needed.

## Turn it on or off

It's an error by default in C++20 and older. The message doesn't mention the name, but `-Wno-invalid-constexpr` accepts the code.
