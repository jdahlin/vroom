# Unused variable: `-Wunused-variable`

You've declared a local variable and never used it.

```cpp
int parse(int count) {
  int total = count * 2;
  int limit = 100;
  return total;
}
```

```console
$ v++ -Wall -c parse.cpp
parse.cpp:3:7: warning: unused variable 'limit' [-Wunused-variable]
    3 |   int limit = 100;
      |       ^
1 warning generated.
```

Often it's a leftover from an earlier version, and you can delete it. Look twice before you do, though. Here `limit` suggests that somebody meant to cap the total and forgot, in which case the fix is to use it:

```cpp
#include <algorithm>

int parse(int count) {
  int total = count * 2;
  int limit = 100;
  return std::min(total, limit);
}
```

Some variables are unused on purpose, such as one that's only read in debug builds. Mark those, and the warning goes away:

```cpp
[[maybe_unused]] int limit = 100;
```

`v++` doesn't warn about an object that does its work in its constructor or destructor, such as a `std::lock_guard`.

## Turn it on or off

`-Wall` includes this warning, and so does `-Wunused`. To get it alone, use `-Wunused-variable`. To turn it off, put `-Wno-unused-variable` after `-Wall`.

In C, a variable that you assign to and never read gives a warning of its own, [`-Wunused-but-set-variable`](unused-but-set-variable.md). `v++` doesn't have that one for C++ yet.
