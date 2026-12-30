# `&&` with a constant number: `-Wconstant-logical-operand`

You've used `&&` or `||` with a number. To test one bit, you need `&`.

```c
int is_writable(int mode) { return mode && 2; }
```

```console
$ v++ -x c -c mode.c
mode.c:1:41: warning: use of logical '&&' with constant operand [-Wconstant-logical-operand]
    1 | int is_writable(int mode) { return mode && 2; }
      |                                         ^  ~
mode.c:1:41: note: use '&' for a bitwise operation
    1 | int is_writable(int mode) { return mode && 2; }
      |                                         ^~
      |                                         &
mode.c:1:41: note: remove constant to silence this warning
    1 | int is_writable(int mode) { return mode && 2; }
      |                                         ^~~~
1 warning generated.
```

`mode && 2` asks whether both are nonzero, and 2 always is. The function returns true for every mode except 0. This version looks at the bit:

```c
int is_writable(int mode) { return mode & 2; }
```

Constants 0 and 1 give no warning, since they're often used as plain false and true. If a named number is a switch and not a set of bits, compare it with zero: `mode && LIMIT != 0`.

## Turn it on or off

In C, it's on by default. `-Wno-constant-logical-operand` turns it off. In C++, `v++` doesn't give it yet.
