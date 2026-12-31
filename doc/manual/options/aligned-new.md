# `new` for types with a large alignment: `-fno-aligned-new`

Some types need an address that's a multiple of 32 or 64, for example for vector instructions. Since C++17, `new` takes care of that by calling another version of `operator new`, which gets the alignment as an argument.

```cpp
struct alignas(64) Block { char data[64]; };

Block *make() { return new Block; }
```

At `-O2`, the second argument is the alignment:

```asm
_Z4makev:
  movl    $64, %edi
  movq    %rdi, %rsi
  jmp     _ZnwmSt11align_val_t
```

With `-fno-aligned-new`, `new` calls the ordinary version, which doesn't know about the alignment:

```asm
_Z4makev:
  movl    $64, %edi
  jmp     _Znwm
```

On x86-64 Linux, that gives you a multiple of 16. The program can then crash when it uses the object, or only run slower.

You need the option if your program replaces `operator new` and has no version with an alignment, or if it runs with an old C++ library that lacks it.

In C++14 and earlier, this is how `new` always works. `-faligned-new` gives you the newer behavior there.
