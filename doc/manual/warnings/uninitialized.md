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

`v++` follows variables with a number, a pointer or a vector in them, not the members of a class. If only some paths miss the value, the name is [`-Wsometimes-uninitialized`](sometimes-uninitialized.md).

[`-ftrivial-auto-var-init=zero`](../options/auto-var-init.md) makes the program behave the same every time, also where no warning finds the mistake.

## Turn it on or off

`-Wall` turns it on, or `-Wuninitialized` alone. `-Wno-uninitialized` turns it off.
