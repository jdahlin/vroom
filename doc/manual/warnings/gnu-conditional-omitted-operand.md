# Condition without a middle part: `-Wgnu-conditional-omitted-operand`

You've written `a ?: b`, which means `a` if it isn't zero, and otherwise `b`. GCC added that to C.

```c
int pick(int chosen) { return chosen ?: 10; }
```

```console
$ v++ -x c -pedantic -c pick.c
pick.c:1:39: warning: use of GNU ?: conditional expression extension, omitting middle operand [-Wgnu-conditional-omitted-operand]
    1 | int pick(int chosen) { return chosen ?: 10; }
      |                                       ^
1 warning generated.
```

In standard C, write the value twice:

```c
int pick(int chosen) { return chosen ? chosen : 10; }
```

The two aren't quite the same: `a ?: b` computes `a` once. If `a` is a call, store its result in a variable first.

## Turn it on or off

In C, `-pedantic` turns it on, or `-Wgnu-conditional-omitted-operand` alone. `-Wno-gnu-conditional-omitted-operand` turns it off. In C++, `v++` accepts the code without a warning.
