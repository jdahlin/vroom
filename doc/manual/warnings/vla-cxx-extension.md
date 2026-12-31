# Array whose size isn't a constant: `-Wvla-cxx-extension`

You've declared an array whose size is known only when the program runs. C has that, and C++ doesn't.

```cpp
void use(int *v);

void work(int n) {
  int values[n];
  use(values);
}
```

```console
$ v++ -c copy.cpp
copy.cpp:4:14: warning: variable length arrays in C++ are a Clang extension [-Wvla-cxx-extension]
    3 | void work(int n) {
      |               - declared here
    4 |   int values[n];
      |              ^ function parameter 'n' with unknown value cannot be used in a constant expression
copy.cpp:4:14: note: function parameter 'n' with unknown value cannot be used in a constant expression
copy.cpp:3:15: note: declared here
1 warning generated.
```

`v++` accepts it, as GCC and clang do. The array is on the stack, so a large `n` crashes the program. Use a `std::vector`:

```cpp
#include <vector>

void use(int *v);

void work(int n) {
  std::vector<int> values(n);
  use(values.data());
}
```

Sometimes the size looks constant and still isn't, by the rules of C++. An example is a size computed from a `const double`. Make the variable `constexpr`. If `v++` can work out the value anyway, it does so and also says [`-Wgnu-folding-constant`](gnu-folding-constant.md).

## Turn it on or off

In C++, it's on by default. `-Wno-vla-cxx-extension` turns it off. In C, `v++` doesn't give it.
