# Division by zero: `-Wdivision-by-zero`

You're dividing by a constant that's zero.

```cpp
#define INTERVAL 0

int rate(int count) { return count / INTERVAL; }
```

```console
$ v++ -c rate.cpp
rate.cpp:3:36: warning: division by zero is undefined [-Wdivision-by-zero]
    3 | int rate(int count) { return count / INTERVAL; }
      |                                    ^
1 warning generated.
```

On x86-64, an integer division by zero stops the program. On arm64 it gives zero. Since C++ and C leave it undefined, the optimizer can also do something else entirely.

The zero mostly comes from a macro or a constant that's set elsewhere. If zero is a valid setting, handle it:

```cpp
#define INTERVAL 0

#if INTERVAL
int rate(int count) { return count / INTERVAL; }
#else
int rate(int count) { return count; }
#endif
```

`%` has the same problem and gives the same warning. The compiler can't see a variable that happens to be zero, so check those yourself.

## Turn it on or off

It's on by default in C and C++. `-Wno-division-by-zero` turns it off.
