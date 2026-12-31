# `==` that works in two directions: `-Wambiguous-reversed-operator`

C++20 can turn `a == b` around and try `b == a`. With your operator, both ways fit equally well.

```cpp
struct Date {
  int day;
  bool operator==(const Date &other) { return day == other.day; }
};

bool same(Date a, Date b) { return a == b; }
```

```console
$ v++ -c date.cpp
date.cpp:6:38: warning: ISO C++20 considers use of overloaded operator '==' (with operand types 'Date' and 'Date') to be ambiguous despite there being a unique best viable function with non-reversed arguments [-Wambiguous-reversed-operator]
    6 | bool same(Date a, Date b) { return a == b; }
      |                                      ^
1 warning generated.
```

The operator isn't `const`, so the left side and the right side have different rules, and turning them around isn't the same thing. Add `const`:

```cpp
struct Date {
  int day;
  bool operator==(const Date &other) const { return day == other.day; }
};

bool same(Date a, Date b) { return a == b; }
```

`v++` picks the operator as you wrote it, so the program does what you expect. Some other compilers refuse the code.

## Turn it on or off

In C++, it's on by default. `-Wno-ambiguous-reversed-operator` turns it off.
