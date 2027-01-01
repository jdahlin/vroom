# Structure without members: `-Wgnu-empty-struct`

You've written a structure with nothing in it. GCC added that to C.

```c
struct Lock {};

struct File { struct Lock lock; int number; };
```

```console
$ v++ -x c -pedantic -c lock.c
lock.c:1:8: warning: empty struct is a GNU extension [-Wgnu-empty-struct]
    1 | struct Lock {};
      |        ^
1 warning generated.
```

Its size is 0 in C and 1 in C++. A header used from both therefore describes two different layouts. Leave the empty one out:

```c
struct File { int number; };
```

If it's empty only in some builds, because of an `#if`, give it one member there.

## Turn it on or off

In C, `-pedantic` turns it on, or `-Wgnu-empty-struct` alone. `-Wno-gnu-empty-struct` turns it off. In C++, `v++` accepts the code without a warning.
