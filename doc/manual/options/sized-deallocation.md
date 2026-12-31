# Size passed to `delete`: `-fno-sized-deallocation`

When you delete an object, the compiler usually knows its size. `v++` passes that to `operator delete`, which saves some allocators the work of looking it up.

```cpp
struct Node { int value[8]; };

void drop(Node *node) { delete node; }
```

At `-O2`, `esi` contains the size, 32 bytes:

```asm
_Z4dropP4Node:
  testq   %rdi, %rdi
  jne     .L1
  retq
.L1:
  movl    $32, %esi
  jmp     _ZdlPvm
```

With `-fno-sized-deallocation`, `delete` calls the version that only gets the address:

```asm
_Z4dropP4Node:
  testq   %rdi, %rdi
  jne     .L1
  retq
.L1:
  jmp     _ZdlPv
```

Use it when you replace `operator delete` and have only the version without a size, or when the program has to run with a C++ library from before C++14.
