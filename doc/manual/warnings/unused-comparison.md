# Comparison whose result is never used: `-Wunused-comparison`

You compare two things and do nothing with the answer. Most often, one equals sign was meant.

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

The fix is one character:

```cpp
void reset(int *count, int start) {
  *count = start;
}
```

For other expressions without an effect, the name is [`-Wunused-value`](unused-value.md).

## Turn it on or off

It's on by default in C and C++. `-Wno-unused-comparison` turns it off.
