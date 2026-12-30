# Code that older standards don't accept: `-Wpre-c23-compat`

These warnings are for code that has to work with an older standard too. They point at what's fine in the one you use now and wasn't in an earlier one.

```c
enum Color : unsigned char { RED, GREEN, BLUE };
```

```console
$ v++ -x c -std=c23 -Wpre-c23-compat -c color.c
color.c:1:6: warning: enumeration types with a fixed underlying type are incompatible with C standards before C23 [-Wpre-c23-compat]
    1 | enum Color : unsigned char { RED, GREEN, BLUE };
      |      ^
1 warning generated.
```

An older C has no way to choose the type of an enumeration. If the header has to work there, leave it out:

```c
enum Color { RED, GREEN, BLUE };
```

`v++` finds only a few features this way. In C, it's the type of an enumeration. In C++, `-Wpre-c++17-compat-pedantic` finds hexadecimal floating-point numbers, and `-Wpre-c++23-compat` finds the suffix `uz`.

Compiling with the older [`-std`](../options/language-standard.md) tells you much more.

## Turn it on or off

It's off by default in C and C++, and `-Wall` doesn't include it. `-Wpre-c23-compat` turns it on. `-Wno-pre-c23-compat` turns it off.
