# Constant outside a type's range: `-Wliteral-range`

You've written a floating-point constant that its type can't represent.

```cpp
float mass = 2e39f;
```

```console
$ v++ -c mass.cpp
mass.cpp:1:14: warning: magnitude of floating-point constant too large for type 'float'; maximum is 3.40282347E+38 [-Wliteral-range]
    1 | float mass = 2e39f;
      |              ^
1 warning generated.
```

The variable becomes infinity. A constant that's too close to zero, such as `1e-400`, becomes zero in the same way. The message tells you the limit for the type.

Often the `f` at the end is the problem, because without it the constant is a `double`:

```cpp
double mass = 2e39;
```

To get infinity on purpose, use `std::numeric_limits<float>::infinity()`, or `INFINITY` from `<math.h>`.

## Turn it on or off

It's on by default in C and C++. `-Wno-literal-range` turns it off.
