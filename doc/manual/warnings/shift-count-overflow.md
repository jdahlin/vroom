# Shift by too many bits: `-Wshift-count-overflow`

You're shifting a value by at least as many bits as it has.

```cpp
unsigned long flag() { return 1 << 40; }
```

```console
$ v++ -c flag.cpp
flag.cpp:1:33: warning: shift count >= width of type [-Wshift-count-overflow]
    1 | unsigned long flag() { return 1 << 40; }
      |                                 ^
1 warning generated.
```

The 1 is an `int` with 32 bits, whatever type the result goes to. A shift by 40 is undefined, and the result can be anything. Start from a value that's wide enough:

```cpp
unsigned long flag() { return 1ul << 40; }
```

A negative count is just as undefined and has its own name, `-Wshift-count-negative`. To shift the other way, use the other operator.

## Turn it on or off

It's on by default in C and C++. `-Wno-shift-count-overflow` turns it off.
