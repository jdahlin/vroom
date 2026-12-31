# Overflow in a constant expression: `-Winteger-overflow`

You've written a calculation with constants whose result doesn't fit its type.

```cpp
long microseconds_per_day() { return 24 * 60 * 60 * 1000000; }
```

```console
$ v++ -c day.cpp
day.cpp:1:51: warning: overflow in expression; result is 500'654'080 with type 'int' [-Winteger-overflow]
    1 | long microseconds_per_day() { return 24 * 60 * 60 * 1000000; }
      |                                                   ^
1 warning generated.
```

The function returns `long`, but that doesn't help. All four numbers are `int`, so the calculation is done as `int` and overflows before the result is converted. Make one of the first two a `long`, and the rest follows:

```cpp
long microseconds_per_day() { return 24L * 60 * 60 * 1000000; }
```

The compiler only sees this with constants. Overflow in a signed calculation with variables is undefined behavior too, and gives no warning. [`-fwrapv`](../options/wrapv.md) gives it a defined result.

## Turn it on or off

It's on by default in C and C++. `-Wno-integer-overflow` turns it off.
