# `nullptr` as a truth value: `-Wnull-conversion`

You've used `nullptr` where a `bool` is expected. It always means false.

```cpp
bool ready(nullptr);
```

```console
$ v++ -c ready.cpp
ready.cpp:1:12: warning: implicit conversion of nullptr constant to 'bool' [-Wnull-conversion]
    1 | bool ready(nullptr);
      |            ^
1 warning generated.
```

Write `false`, if that's what you mean:

```cpp
bool ready = false;
```

When you see this in a function call, look at the parameters. You may have left one out, so that `nullptr` landed on the wrong one.

## Turn it on or off

In C++, it's on by default. `-Wno-null-conversion` turns it off.
