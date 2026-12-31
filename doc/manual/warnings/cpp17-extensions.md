# Newer C++ than you asked for: `-Wc++17-extensions`

You use a feature of C++ that's newer than the standard you compile for. `v++` accepts it anyway.

```cpp
struct Point { int x, y; };

int sum(Point p) {
  auto [x, y] = p;
  return x + y;
}
```

```console
$ v++ -std=c++14 -c point.cpp
point.cpp:4:9: warning: structured binding declarations are a C++17 extension [-Wc++17-extensions]
    4 |   auto [x, y] = p;
      |         ^
1 warning generated.
```

Another compiler, or an older one, may refuse the code. If you're free to choose, ask for the newer standard:

```sh
v++ -std=c++17 -c point.cpp
```

Otherwise, write it in the older way. `-pedantic-errors` turns these warnings into errors, which helps in a project that promises to support an old standard.

The number in the name says which standard has the feature: `-Wc++11-extensions`, `-Wc++17-extensions`, `-Wc++23-extensions`, and `-Wc++26-extensions`. Messages about C++26 call it C++2c, its name while it was being written. Two small features have names of their own: [`-Wc++14-binary-literal`](cpp14-binary-literal.md) and [`-Wdelimited-escape-sequence-extension`](delimited-escape-sequence-extension.md).

`v++` doesn't notice every newer feature. The only certain test is to compile with the oldest compiler that you support.

## Turn it on or off

In C++, it's on by default. `-Wno-c++17-extensions` turns it off.
