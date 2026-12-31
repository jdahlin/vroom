# Enumeration and variable in one declaration: `-Welaborated-enum-base`

You choose the type of an enumeration and declare a variable in the same line.

```c
enum State : int current;
```

```console
$ v++ -x c -std=c23 -c state.c
state.c:1:12: error: non-defining declaration of enumeration with a fixed underlying type must be standalone [-Welaborated-enum-base]
    1 | enum State : int current;
      |            ^
1 error generated.
```

The type can only be given where the enumeration is declared. Divide the line in two:

```c
enum State : int { OFF, ON };

enum State current;
```

## Turn it on or off

It's an error in C and C++, and you can't turn it off.
