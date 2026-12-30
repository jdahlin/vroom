# `#pragma` with a mistake: `-Wignored-pragmas`

`v++` knows this `#pragma`, but you've made a mistake in it, so it has no effect.

```cpp
#pragma pack(push, 3)
struct Packet { char kind; int size; };
#pragma pack(pop)
```

```console
$ v++ -c packet.cpp
packet.cpp:1:9: warning: expected #pragma pack parameter to be '1', '2', '4', '8', or '16' [-Wignored-pragmas]
    1 | #pragma pack(push, 3)
      |         ^
packet.cpp:3:9: warning: #pragma pack(pop, ...) failed: stack empty [-Wignored-pragmas]
    3 | #pragma pack(pop)
      |         ^
2 warnings generated.
```

This matters more than an unknown one. The structure now has its normal layout, and won't match the file or device that it was written for. The number has to be 1, 2, 4, 8, or 16:

```cpp
#pragma pack(push, 1)
struct Packet { char kind; int size; };
#pragma pack(pop)
```

`-Wpragmas` is the name if `#pragma redefine_extname` is used on something that it can't rename, such as a `static` function.

## Turn it on or off

It's on by default in C and C++. `-Wno-ignored-pragmas` turns it off.
