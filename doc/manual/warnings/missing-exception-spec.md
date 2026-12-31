# Declarations that disagree about exceptions: `-Wmissing-exception-spec`

You declare a function again, and only one of the declarations says that it doesn't throw.

```cpp
extern "C" int read_clock() __attribute__((nothrow));
extern "C" int read_clock();
```

```console
$ v++ -c clock.cpp
clock.cpp:2:16: warning: 'read_clock' is missing exception specification '__attribute__((nothrow))' [-Wmissing-exception-spec]
    1 | extern "C" int read_clock() __attribute__((nothrow));
      |                - previous declaration is here
    2 | extern "C" int read_clock();
      |                ^
clock.cpp:1:16: note: previous declaration is here
1 warning generated.
```

The first one counts. Make them the same, so that nobody has to guess:

```cpp
extern "C" int read_clock() __attribute__((nothrow));
extern "C" int read_clock() __attribute__((nothrow));
```

It often happens when you declare a function of the C library yourself. Include its header instead. If the first declaration has `noexcept`, the difference is an error.

When you replace `operator delete`, the name is [`-Wimplicit-exception-spec-mismatch`](implicit-exception-spec-mismatch.md).

## Turn it on or off

In C++, it's on by default. `-Wno-missing-exception-spec` turns it off.
