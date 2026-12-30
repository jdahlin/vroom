# `= default` that gives nothing: `-Wdefaulted-function-deleted`

You've asked the compiler to write a function with `= default`, but it can't, so it deletes the function instead.

```cpp
struct Address { int street, number; };

struct User {
  int id;
  Address address;
  bool operator==(const User &) const = default;
};
```

```console
$ v++ -c user.cpp
user.cpp:6:8: warning: explicitly defaulted equality comparison operator is implicitly deleted [-Wdefaulted-function-deleted]
    6 |   bool operator==(const User &) const = default;
      |        ^
1 warning generated.
```

To compare two users, the compiler needs to compare their addresses, and `Address` has no `==`. You'd otherwise find out only when you use it. Add the missing part:

```cpp
struct Address {
  int street, number;
  bool operator==(const Address &) const = default;
};

struct User {
  int id;
  Address address;
  bool operator==(const User &) const = default;
};
```

If you don't want the function, write `= delete`, so that readers can see it.

## Limits

`v++` reports comparison operators, and copy or move operators with unusual parameters. It says nothing when a reference or `const` member makes assignment impossible.

## Turn it on or off

In C++, it's on by default. `-Wno-defaulted-function-deleted` turns it off.
