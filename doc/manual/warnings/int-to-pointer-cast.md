# Small integer cast to a pointer: `-Wint-to-pointer-cast`

You turn an `int` into a pointer. On a 64-bit system, an `int` has room for only half of an address.

```c
struct Node *find(int address) { return (struct Node *)address; }
```

```console
$ v++ -x c -c pass.c
pass.c:1:41: warning: cast to 'struct Node *' from smaller integer type 'int' [-Wint-to-pointer-cast]
    1 | struct Node *find(int address) { return (struct Node *)address; }
      |                                         ^~~~~~~~~~~~~~~~~~~~~~
1 warning generated.
```

If the number is an address, keep it in a `uintptr_t` all the way:

```c
#include <stdint.h>

struct Node *find(uintptr_t address) { return (struct Node *)address; }
```

For a cast to `void *`, the name is `-Wint-to-void-pointer-cast`. You see that one when a program passes a number through a `void *`, for example to a new thread. That's safe if you cast by way of `intptr_t` in both directions, as in `(void *)(intptr_t)number`.

[`-Wpointer-to-int-cast`](pointer-to-int-cast.md) finds the other direction.

## Turn it on or off

In C, it's on by default. `-Wno-int-to-pointer-cast` turns it off. In C++, `v++` doesn't give it yet.
