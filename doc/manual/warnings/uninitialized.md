# Variable read before it has a value: `-Wuninitialized`

You read a variable that hasn't been given a value.

```c
int total(int price, int tax) {
  int total;
  total += price;
  total += tax;
  return total;
}
```

```console
$ v++ -x c -Wall -c total.c
total.c:3:3: warning: variable 'total' is uninitialized when used here [-Wuninitialized]
    3 |   total += price;
      |   ^~~~~
total.c:2:12: note: initialize the variable 'total' to silence this warning
    2 |   int total;
      |            ^
      |             = 0
1 warning generated.
```

`+=` reads `total` first, and it contains whatever was in its register or place on the stack. Start from zero:

```c
int total(int price, int tax) {
  int total = 0;
  total += price;
  total += tax;
  return total;
}
```

`v++` doesn't see every case. It says nothing if the first `+=` is inside a loop, for example. If only some paths miss the value, the name is [`-Wsometimes-uninitialized`](sometimes-uninitialized.md).

C++ code gets no help from `v++` with this yet. [`-ftrivial-auto-var-init=zero`](../options/auto-var-init.md) at least makes the program behave the same every time.

## Turn it on or off

In C, `-Wall` turns it on, or `-Wuninitialized` alone. `-Wno-uninitialized` turns it off. In C++, `v++` doesn't give it yet.
