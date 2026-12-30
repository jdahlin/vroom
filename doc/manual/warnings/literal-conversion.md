# Decimal constant stored in an integer: `-Wliteral-conversion`

You've stored a constant with decimals in an integer type. The part after the point disappears.

```cpp
int delay = 2.5;
```

```console
$ v++ -c delay.cpp
delay.cpp:1:13: warning: implicit conversion from 'double' to 'int' changes value from 2.5 to 2 [-Wliteral-conversion]
    1 | int delay = 2.5;
      |             ^
1 warning generated.
```

The conversion cuts and doesn't round, so 2.9 also becomes 2. Use a type that has decimals, or change the unit so that you don't need them:

```cpp
double delay_seconds = 2.5;
int delay_milliseconds = 2500;
```

You get the same warning with other words for a constant that's far too large, as in `int n = 1e20;`. That one is undefined behavior, so the result can be anything.

## Turn it on or off

It's on by default in C and C++. `-Wno-literal-conversion` turns it off.
