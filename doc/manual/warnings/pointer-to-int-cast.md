# Cast between a pointer and a smaller integer: `-Wpointer-to-int-cast`

You cast a pointer to an integer type that's too small for it. On a 64-bit system, an `int` has room for only half of an address.

```c
struct Node;

int hash(struct Node *node) { return (int)node % 64; }
```

```console
$ v++ -x c -c hash.c
hash.c:3:38: warning: cast to smaller integer type 'int' from 'struct Node *' [-Wpointer-to-int-cast]
    3 | int hash(struct Node *node) { return (int)node % 64; }
      |                                      ^~~~~~~~~
1 warning generated.
```

Use `uintptr_t`, which is always large enough:

```c
#include <stdint.h>

struct Node;

int hash(struct Node *node) { return (int)((uintptr_t)node % 64); }
```

The name depends on the types: `-Wvoid-pointer-to-int-cast` for a `void *`, and `-Wpointer-to-enum-cast` and `-Wvoid-pointer-to-enum-cast` for an enumeration.

`-Wint-to-pointer-cast` and `-Wint-to-void-pointer-cast` find the other direction. You see those when a program passes a number through a `void *`, for example to a new thread. Cast it by way of `intptr_t` in both directions.

In C++, a cast like this is an error.

## Turn it on or off

In C, it's on by default. `-Wno-pointer-to-int-cast` turns it off.
