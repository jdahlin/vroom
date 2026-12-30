# Result never used: `-Wunused-value`

You've written an expression as a statement of its own, and it has no effect.

```cpp
void reset(int *count, int start) {
  *count == start;
}
```

```console
$ v++ -c reset.cpp
reset.cpp:2:10: warning: equality comparison result unused [-Wunused-comparison]
    2 |   *count == start;
      |          ^
1 warning generated.
```

This compares and forgets the answer. One equals sign too many is the most common reason, and a comparison has its own name for that, `-Wunused-comparison`. The fix:

```cpp
void reset(int *count, int start) {
  *count = start;
}
```

For other expressions, such as `count + 1;` or the left side of a comma, the name is `-Wunused-value`. In C++ you also get it when you ignore the result of a function marked `const` or `pure`. A function like that does nothing except compute its result.

To throw a value away on purpose, write `(void)` before it.

## Turn it on or off

It's on by default in C and C++. `-Wno-unused-value` turns it off.
