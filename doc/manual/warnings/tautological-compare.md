# Comparison with only one possible result: `-Wtautological-compare`

You've written a comparison whose result is known before the program runs. Most often it's a typing mistake.

```c
struct Size { int width, height; };

int same(struct Size a, struct Size b) {
  return a.width == b.width && b.height == b.height;
}
```

```console
$ v++ -x c -c same.c
same.c:4:41: warning: self-comparison always evaluates to true [-Wtautological-compare]
    4 |   return a.width == b.width && b.height == b.height;
      |                                         ^
      = help: both sides are the same object: was another one meant?
1 warning generated.
```

The second half compares `b.height` with itself. One letter fixes it:

```c
struct Size { int width, height; };

int same(struct Size a, struct Size b) {
  return a.width == b.width && a.height == b.height;
}
```

Two more names cover similar mistakes. `-Wtautological-constant-out-of-range-compare` finds a comparison with a number that the type can't hold. An example is `c == 300` when `c` is an `unsigned char`. `-Wtautological-pointer-compare` finds a test of whether a variable's own address is null, which it never is.

## Turn it on or off

In C, it's on by default. `-Wno-tautological-compare` turns it off. In C++, `v++` doesn't give it yet.
