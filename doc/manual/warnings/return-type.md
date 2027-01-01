# Missing return: `-Wreturn-type`

Your function promises to return a value, but there's a way to reach its end without a `return`.

```c
int sign(int n) {
  if (n > 0)
    return 1;
  if (n < 0)
    return -1;
}
```

```console
$ v++ -x c -c sign.c
sign.c:6:1: warning: non-void function does not return a value in all control paths [-Wreturn-type]
    2 |   if (n > 0)
      |       ~~~~~ (1) 'n > 0' is false
    3 |     return 1;
    4 |   if (n < 0)
      |       ~~~~~ (2) 'n < 0' is false
    5 |     return -1;
    6 | }
      | ^ (3) 'sign' ends here without a return
      = help: 'sign' returns 'int': end it with a return statement
```

The numbered steps show how to get there. Here it takes an `n` that's neither positive nor negative, so the case that's missing is zero:

```c
int sign(int n) {
  if (n > 0)
    return 1;
  if (n < 0)
    return -1;
  return 0;
}
```

Take this one seriously. A caller that uses the missing value gets whatever happened to be in a register. In C++ it's worse: reaching the end is undefined behavior even if nobody looks at the result.

## Turn it on or off

This warning is on by default, and `-Wno-return-type` turns it off.

In C++, a call of a function that does nothing but `throw` counts as one that doesn't return, if the function is defined before the call and isn't virtual or a function template. For any other function, declare it `[[noreturn]]`.

In C++, `v++` doesn't know that a call doesn't return if it goes through a parameter or a `typedef` declared `noreturn`. Put `__builtin_unreachable();` after such a call.
