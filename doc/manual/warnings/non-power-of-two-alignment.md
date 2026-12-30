# Alignment that isn't a power of two: `-Wnon-power-of-two-alignment`

You ask a function for memory with an alignment that isn't a power of two. No such alignment exists.

```cpp
void *allocate(int alignment) __attribute__((alloc_align(1)));

void *block() { return allocate(24); }
```

```console
$ v++ -c pool.cpp
pool.cpp:3:33: warning: requested alignment is not a power of 2 [-Wnon-power-of-two-alignment]
    3 | void *block() { return allocate(24); }
      |                                 ^
1 warning generated.
```

Use the next power of two:

```cpp
void *allocate(int alignment) __attribute__((alloc_align(1)));

void *block() { return allocate(32); }
```

If you meant the size, check the order of the arguments. `v++` knows which one is the alignment from the attribute `alloc_align`.

## Turn it on or off

In C++, it's on by default. `-Wno-non-power-of-two-alignment` turns it off. In C, `v++` doesn't give it.
