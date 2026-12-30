# Unusual `main`: `-Wmain`

Your `main` has parameters other than the usual ones.

```cpp
int main(int argc) { return argc; }
```

```console
$ v++ -c main.cpp
main.cpp:1:5: warning: only one parameter on 'main' declaration [-Wmain]
    1 | int main(int argc) { return argc; }
      |     ^
1 warning generated.
```

The system starts a program with two arguments, the count and the words. Take both, or none:

```cpp
int main(int argc, char **argv) { return argc; }
```

A `main` that ends in `...` gives the same warning. With `-pedantic`, so does calling `main` yourself or taking its address, which C++ forbids.

## Turn it on or off

In C++, it's on by default. `-Wno-main` turns it off. In C, `v++` doesn't give it.
