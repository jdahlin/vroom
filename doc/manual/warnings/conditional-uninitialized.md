# Variable that may have no value: `-Wconditional-uninitialized`

You read a variable that gets its value in a loop or under a condition, and `v++` can't tell whether that always happens.

```cpp
int last(int count) {
  int line;
  for (int i = 0; i < count; i++)
    line = i;
  return line;
}
```

```console
$ v++ -Wconditional-uninitialized -c last.cpp
last.cpp:5:10: warning: variable 'line' may be uninitialized when used here [-Wconditional-uninitialized]
    2 |   int line;
      |           - initialize the variable 'line' to silence this warning
  ...
    5 |   return line;
      |          ^
last.cpp:2:11: note: initialize the variable 'line' to silence this warning
1 warning generated.
```

If `count` is zero, the loop never runs and `line` has no value. Say what the answer is then:

```cpp
int last(int count) {
  int line = -1;
  for (int i = 0; i < count; i++)
    line = i;
  return line;
}
```

This one is often wrong. Your code may know that `count` is never zero, and `v++` doesn't. That's why `-Wall` leaves it out. When a single condition decides it, you get [`-Wsometimes-uninitialized`](sometimes-uninitialized.md) instead, which is rarely wrong.

## Turn it on or off

`-Wconditional-uninitialized` turns it on. `-Wall` and `-Wextra` don't.
