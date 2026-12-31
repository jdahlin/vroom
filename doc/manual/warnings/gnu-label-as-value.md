# Address of a label: `-Wgnu-label-as-value`

You take the address of a label with `&&`, or jump to one with `goto *`. GCC added both to C.

```c
int run(const int *code) {
  static void *steps[] = {&&stop, &&add};
  int sum = 0;
  goto *steps[*code];
add:
  sum += *++code;
  goto *steps[*++code];
stop:
  return sum;
}
```

```console
$ v++ -x c -pedantic -c run.c
run.c:2:27: warning: use of GNU address-of-label extension [-Wgnu-label-as-value]
    2 |   static void *steps[] = {&&stop, &&add};
      |                           ^
run.c:2:35: warning: use of GNU address-of-label extension [-Wgnu-label-as-value]
    2 |   static void *steps[] = {&&stop, &&add};
      |                                   ^
run.c:4:8: warning: use of GNU indirect-goto extension [-Wgnu-label-as-value]
    4 |   goto *steps[*code];
      |        ^
run.c:7:8: warning: use of GNU indirect-goto extension [-Wgnu-label-as-value]
    7 |   goto *steps[*++code];
      |        ^
4 warnings generated.
```

Interpreters use this to jump from one instruction directly to the next. In standard C, use a `switch`:

```c
int run(const int *code) {
  int sum = 0;
  for (;; code++) {
    switch (*code) {
    case 0: return sum;
    case 1: sum += *++code;
    }
  }
}
```

## Turn it on or off

In C, `-pedantic` turns it on, or `-Wgnu-label-as-value` alone. `-Wno-gnu-label-as-value` turns it off. In C++, `v++` accepts the code without a warning.
