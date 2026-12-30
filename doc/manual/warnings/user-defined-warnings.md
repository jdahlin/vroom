# Warning written by a library: `-Wuser-defined-warnings`

The author of a function wrote this warning. It's a condition that the compiler checks at each call.

```cpp
int half(int n)
    __attribute__((diagnose_if(n % 2, "half() drops the remainder", "warning")));

int result() { return half(7); }
```

```console
$ v++ -c half.cpp
half.cpp:4:23: warning: half() drops the remainder [-Wuser-defined-warnings]
    4 | int result() { return half(7); }
      |                       ^
1 warning generated.
```

What to do depends on the text. Here an even number, or a `double`, solves it:

```cpp
int half(int n)
    __attribute__((diagnose_if(n % 2, "half() drops the remainder", "warning")));

int result() { return half(8); }
```

You can use `diagnose_if` in your own headers. Write `"error"` instead of `"warning"` to refuse the call. It only works for arguments that the compiler knows, and stays silent about variables.

## Turn it on or off

In C++, it's on by default. `-Wno-user-defined-warnings` turns it off. In C, `v++` doesn't give it.
