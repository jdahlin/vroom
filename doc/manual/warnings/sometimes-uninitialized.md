# Variable without a value on some paths: `-Wsometimes-uninitialized`

You read a variable that only gets a value if a condition is true.

```c
int size(int large) {
  int bytes;
  if (large)
    bytes = 4096;
  return bytes;
}
```

```console
$ v++ -x c -Wall -c size.c
size.c:3:7: warning: variable 'bytes' is used uninitialized whenever 'if' condition is false [-Wsometimes-uninitialized]
    3 |   if (large)
      |   ----^~~~~-
      |   |
      |   remove the 'if' if its condition is always true
    4 |     bytes = 4096;
      | ----
    5 |   return bytes;
      |          ----- uninitialized use occurs here
size.c:5:10: note: uninitialized use occurs here
size.c:3:3: note: remove the 'if' if its condition is always true
size.c:2:12: note: initialize the variable 'bytes' to silence this warning
    2 |   int bytes;
      |            ^
      |             = 0
1 warning generated.
```

If `large` is zero, `bytes` contains whatever was in its register or place on the stack. That can look right in a test and fail elsewhere. Give it a value in every case:

```c
int size(int large) {
  int bytes = 512;
  if (large)
    bytes = 4096;
  return bytes;
}
```

Don't add `= 0` only to quiet the message. If zero isn't a sensible answer, you've hidden the bug from the compiler too.

When no path sets the variable, the name is [`-Wuninitialized`](uninitialized.md). When `v++` can't name the condition, it's [`-Wconditional-uninitialized`](conditional-uninitialized.md).

## Turn it on or off

`-Wall` turns it on, or `-Wsometimes-uninitialized` alone. `-Wno-sometimes-uninitialized` turns it off.
