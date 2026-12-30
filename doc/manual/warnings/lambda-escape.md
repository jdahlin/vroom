# Lambda that outlives its variables: `-Wlambda-escape`

A lambda with `[&]` refers to the variables around it. If you store the lambda where it can live longer than they do, it ends up with references to nothing.

```cpp
template <class F> struct Timer {
  F callback;
};
template <class F> Timer(F) -> Timer<F>;

int start() {
  int count = 0;
  Timer timer{[&] { return ++count; }};
  return timer.callback();
}
```

```console
$ v++ -Wlambda-escape -c timer.cpp
timer.cpp:2:5: warning: a lambda that captures by reference escapes its scope: field [-Wlambda-escape]
    2 |   F callback;
      |     ^
1 warning generated.
```

The warning is strict. It reports every lambda like this that's stored in a member, returned, or allocated with `new`, and doesn't check how long it's kept. The example works, since `timer` is gone before `count` is. That's why you have to turn the warning on yourself.

Capturing by value is always safe:

```cpp
template <class F> struct Timer {
  F callback;
};
template <class F> Timer(F) -> Timer<F>;

int start() {
  int count = 1;
  Timer timer{[count] { return count; }};
  return timer.callback();
}
```

Only `v++` has this warning. clang and GCC don't know the name, so leave the option out when you compile with them.

## Turn it on or off

It's off by default, and `-Wall` doesn't include it. `-Wlambda-escape` turns it on. `-Wno-lambda-escape` turns it off.
