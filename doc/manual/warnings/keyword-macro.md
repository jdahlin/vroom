# Keyword redefined as a macro: `-Wkeyword-macro`

You've defined a macro with the name of a C++ keyword.

```cpp
#define private public

class Account {
  private:
  int balance;
};
```

```console
$ v++ -pedantic -c test.cpp
test.cpp:1:9: warning: keyword is hidden by macro definition [-Wkeyword-macro]
    1 | #define private public
      |         ^
1 warning generated.
```

Everything after this line sees the changed keyword, including the standard library's headers, and C++ doesn't allow that. Tests sometimes do it to reach private members. A friend class is a cleaner way:

```cpp
class Account {
  friend class AccountTest;
  int balance;
};
```

[`-fno-access-control`](../options/access-control.md) is another way, for a test that you can't change the class for.

## Turn it on or off

In C++, `-pedantic` turns it on. `-Wno-keyword-macro` turns it off. In C, `v++` doesn't give it.
