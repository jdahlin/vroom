# Function declared but not defined: `-Wundefined-internal`

You call a function that has to be defined in this file, and it isn't.

```cpp
static int next_token();

int parse() { return next_token(); }
```

```console
$ v++ -c parse.cpp
parse.cpp:1:12: warning: function 'next_token' has internal linkage but is not defined [-Wundefined-internal]
    1 | static int next_token();
      |            ^
    2 | 
    3 | int parse() { return next_token(); }
      |                      - used here
parse.cpp:3:22: note: used here
1 warning generated.
```

A `static` function exists only in its own file, so linking fails. Define it, or remove `static` if the function lives in another file:

```cpp
int next_token();

int parse() { return next_token(); }
```

For an `inline` function, the name is `-Wundefined-inline`. Every file that uses such a function needs its body, so put the body in the header.

## Turn it on or off

In C++, it's on by default. `-Wno-undefined-internal` turns it off. In C, `v++` doesn't give it.
