# Variable read before it has a value: `-Wuninitialized`

You read a variable that hasn't been given a value, at least in some cases.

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

`-Wsometimes-uninitialized` is the name when only some paths miss the value, as here. When no path sets it, the name is `-Wuninitialized`.

Don't add `= 0` only to quiet the message. If zero isn't a sensible answer, you've hidden the bug from the compiler too.

C++ code gets no help from `v++` with this yet. [`-ftrivial-auto-var-init=zero`](../options/auto-var-init.md) at least makes the program behave the same every time.

## Turn it on or off

In C, `-Wall` turns it on, or `-Wuninitialized` alone. `-Wno-uninitialized` turns it off. In C++, `v++` doesn't give it yet.
