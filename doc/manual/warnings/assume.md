# Assumption that would do something: `-Wassume`

You've given `[[assume]]` an expression that would do something if it ran, such as a function call. It's never run, so `v++` ignores the whole assumption.

```cpp
int count();

int average(int total) {
  [[assume(count() > 0)]];
  return total / count();
}
```

```console
$ v++ -c average.cpp
average.cpp:4:20: warning: assumption is ignored because it contains (potential) side-effects [-Wassume]
    4 |   [[assume(count() > 0)]];
      |                    ^
1 warning generated.
```

An assumption only tells the optimizer what's true. Get the value first, and then make the assumption about the variable:

```cpp
int count();

int average(int total) {
  int n = count();
  [[assume(n > 0)]];
  return total / n;
}
```

If the assumption can be false, use an `if`. A false assumption makes the program's behavior undefined.

## Turn it on or off

In C++, it's on by default. `-Wno-assume` turns it off.
