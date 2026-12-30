# Side effect that never happens: `-Wunevaluated-expression`

You've put something that changes a value inside `noexcept`. That only looks at the expression and never runs it, so the change doesn't happen.

```cpp
bool next(int &i) {
  bool safe = noexcept(++i);
  return safe;
}
```

```console
$ v++ -c next.cpp
next.cpp:2:24: warning: expression with side effects has no effect in an unevaluated context [-Wunevaluated-expression]
    2 |   bool safe = noexcept(++i);
      |                        ^
1 warning generated.
```

`i` keeps its value. Do the two things one at a time:

```cpp
bool next(int &i) {
  bool safe = noexcept(i + 1);
  ++i;
  return safe;
}
```

`sizeof` and `decltype` don't run their operand either. `v++` doesn't warn about `sizeof(i++)` yet, so watch out for macros that use their argument in `sizeof`.

## Turn it on or off

In C++, it's on by default. `-Wno-unevaluated-expression` turns it off. In C, `v++` doesn't give it.
