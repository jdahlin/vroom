# Result never used: `-Wunused-value`

You've written an expression as a statement of its own, and it has no effect.

```cpp
int move(int position, int step) {
  position + step;
  return position;
}
```

```console
$ v++ -c move.cpp
move.cpp:2:12: warning: expression result unused [-Wunused-value]
    2 |   position + step;
      |            ^
1 warning generated.
```

The sum is computed and thrown away. This was probably meant:

```cpp
int move(int position, int step) {
  position += step;
  return position;
}
```

In C++, you also get it when you ignore the result of a function marked `const` or `pure`. A function like that does nothing except compute its result. A comparison has a name of its own, [`-Wunused-comparison`](unused-comparison.md).

To throw a value away on purpose, write `(void)` before it.

## Turn it on or off

It's on by default in C and C++. `-Wno-unused-value` turns it off.
