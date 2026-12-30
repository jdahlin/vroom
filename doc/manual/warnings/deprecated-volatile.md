# Unclear use of `volatile`: `-Wdeprecated-volatile`

You use the result of an assignment to a `volatile` variable. C++20 discourages that.

```cpp
volatile int port;

int start() { return port = 1; }
```

```console
$ v++ -c port.cpp
port.cpp:3:22: warning: use of result of assignment to object of volatile-qualified type 'volatile int' is deprecated [-Wdeprecated-volatile]
    3 | int start() { return port = 1; }
      |                      ^
1 warning generated.
```

It isn't clear whether this reads the variable again after writing it. For a hardware register, that matters. Write the two steps that you mean:

```cpp
volatile int port;

int start() {
  port = 1;
  return 1;
}
```

C++20 also discourages `port++` and similar. `v++` doesn't warn about those yet.

## Turn it on or off

In C++, it's on by default. `-Wno-deprecated-volatile` turns it off.
