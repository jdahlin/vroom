# Value loses information in braces: `-Wc++11-narrowing`

You've put a value in braces, and its type can hold more than the type you're initializing.

```cpp
char letter(int code) {
  char c{code};
  return c;
}
```

```console
$ v++ -c letter.cpp
letter.cpp:2:10: error: non-constant-expression cannot be narrowed from type 'int' to 'char' in initializer list [-Wc++11-narrowing]
    2 |   char c{code};
      |          ^ insert an explicit cast to silence this issue
letter.cpp:2:10: note: insert an explicit cast to silence this issue
1 error generated.
```

Braces don't allow a conversion that can lose something. With `=` the same code compiles without a word, so the braces have found a place worth checking. If you know that the value fits, say so:

```cpp
char letter(int code) {
  char c{static_cast<char>(code)};
  return c;
}
```

A constant is fine when it fits: `char c{65}` compiles, and `char c{300}` doesn't.

Old code sometimes has long tables that break this rule. There, it can make sense to turn the check off for one file.

## Turn it on or off

In C++, it's an error by default. `-Wno-error=c++11-narrowing` makes it a warning. `-Wno-c++11-narrowing` accepts the code without a word.
