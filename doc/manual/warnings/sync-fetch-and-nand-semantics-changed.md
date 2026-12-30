# `__sync_fetch_and_nand`: `-Wsync-fetch-and-nand-semantics-changed`

You use `__sync_fetch_and_nand`, or `__sync_nand_and_fetch`. GCC changed what they do in version 4.4, in 2009.

```c
int clear(int *bits) { return __sync_fetch_and_nand(bits, 1); }
```

```console
$ v++ -x c -c bits.c
bits.c:1:60: warning: the semantics of this intrinsic changed with GCC version 4.4 - the newer semantics are provided here [-Wsync-fetch-and-nand-semantics-changed]
    1 | int clear(int *bits) { return __sync_fetch_and_nand(bits, 1); }
      |                               ~~~~~~~~~~~~~~~~~~~~~        ^
1 warning generated.
```

Before, they computed `~old & value`, and since then `~(old & value)`. `v++` does the latter. If the code is older than that, check which one it needs.

The newer functions have only one meaning:

```c
int clear(int *bits) { return __atomic_fetch_nand(bits, 1, __ATOMIC_SEQ_CST); }
```

## Turn it on or off

In C, it's on by default. `-Wno-sync-fetch-and-nand-semantics-changed` turns it off. In C++, `v++` doesn't give it yet.
