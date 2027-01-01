# Variable without a value, passed as `const`: `-Wuninitialized-const-pointer`

You pass a variable that has no value to a function that can only read it.

```cpp
void store(const int *value);
void save() {
  int pages;
  store(&pages);
}
```

```console
$ v++ -Wall -c save.cpp
save.cpp:4:10: warning: variable 'pages' is uninitialized when passed as a const pointer argument here [-Wuninitialized-const-pointer]
    4 |   store(&pages);
      |          ^
1 warning generated.
```

The parameter is a pointer to `const`, so `store` isn't there to fill `pages` in. Give the variable its value first:

```cpp
void store(const int *value);
void save() {
  int pages = 0;
  store(&pages);
}
```

If the function does write through the pointer, remove `const` from its parameter.

In C++, a `const` reference has the same problem, and the name is `-Wuninitialized-const-reference`. You get neither for a variable that another warning of this kind already names.

## Turn it on or off

`-Wall` or `-Wuninitialized` turns both on. `-Wno-uninitialized-const-pointer` and `-Wno-uninitialized-const-reference` turn them off.
