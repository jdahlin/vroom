# Array of size 0: `-Wzero-length-array`

You've declared an array with no elements. It's an old way to say that more data follows the structure.

```c
struct Packet {
  int length;
  char data[0];
};
```

```console
$ v++ -x c -pedantic -c packet.c
packet.c:3:13: warning: zero size arrays are an extension [-Wzero-length-array]
    3 |   char data[0];
      |             ^
1 warning generated.
```

Since C99, there's a standard way to write that. Leave out the number:

```c
struct Packet {
  int length;
  char data[];
};
```

C++ doesn't have this form, but `v++` accepts both there.

## Turn it on or off

In C, `-pedantic` turns it on, or `-Wzero-length-array` alone. `-Wno-zero-length-array` turns it off. In C++, `v++` accepts the code without a warning.
