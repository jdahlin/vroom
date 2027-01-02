# Call with a warning from its author: `-Wattribute-warning`

Whoever wrote this function put the `warning` attribute on it, with a message for people who call it. `v++` prints that message.

```cpp
__attribute__((warning("use read_all"))) int read_some(int file);

int first(int file) {
  return read_some(file);
}
```

```console
$ v++ -c file.cpp
file.cpp:4:10: warning: call to 'read_some(int)' declared with 'warning' attribute: use read_all [-Wattribute-warning]
    4 |   return read_some(file);
      |          ^
1 warning generated.
```

Do what the message says. The C library uses this for mistakes that only show after optimization, such as a buffer that's too small.

The warning comes when the code is made, so a call that the optimizer has removed gives none. That's why you can see it at `-O0` but not at `-O2`. The `error` attribute works the same way, but stops the build.

## Turn it on or off

It's on by default in C and C++. `-Wno-attribute-warning` turns it off.
