# Pragmas

A `#pragma` line gives the compiler an instruction in the middle of a file. This page lists the ones that `v++` knows.

```c
#pragma pack(push, 1)
struct header { char kind; int length; };
#pragma pack(pop)
```

The structure takes 5 bytes instead of 8.

| Pragma | What it asks for | C | C++ |
| --- | --- | --- | --- |
| `#pragma once` | read this header once | yes | yes |
| `#pragma pack` | no gaps between members | yes | yes |
| `#pragma GCC diagnostic`, `#pragma clang diagnostic` | turn a warning on or off | yes | yes |
| `#pragma GCC system_header` | no warnings from this file | yes | yes |
| `#pragma GCC visibility` | what other libraries see | yes | yes |
| `#pragma push_macro`, `pop_macro` | save a macro, and get it back | yes | yes |
| `#pragma weak`, `#pragma redefine_extname` | as the attributes; another name | yes | yes |
| `#pragma message` | print a message | ignored | yes |
| `#pragma STDC FP_CONTRACT` | allow `a * b + c` in one step | yes | yes |
| `#pragma clang fp contract` | the same | ignored | yes |
| `#pragma GCC poison` | an error if the name is used | ignored | ignored |
| `#pragma GCC target` | instructions for the functions below | ignored | ignored |
| `#pragma GCC optimize`, `#pragma clang optimize off` | another level of optimization | ignored | ignored |
| `#pragma clang attribute` | an attribute for many functions | ignored | ignored |
| `#pragma clang section` | where data goes | ignored | ignored |
| `#pragma clang loop`, `#pragma GCC unroll`, `#pragma GCC ivdep` | how to optimize a loop | ignored | ignored |
| `#pragma omp` | OpenMP | ignored | ignored |

"Ignored" means that you get no message and that nothing changes.

`#pragma GCC target` is the one that stops programs from compiling. Code that uses AVX2 functions after it gets an error, since AVX2 is still off. Use the attribute on each function instead:

```c
#include <immintrin.h>

__attribute__((target("avx2")))
__m256i twice(__m256i a) { return _mm256_add_epi8(a, a); }
```

## Pragmas that `v++` doesn't know

In C++, [`-Wunknown-pragmas`](../warnings/unknown-pragmas.md), which is part of `-Wall`, warns about them. In C, there's no warning.

```console
$ v++ -Wall -c sum.cpp
sum.cpp:4:9: warning: unknown pragma ignored [-Wunknown-pragmas]
    4 | #pragma foo bar
      |         ^
1 warning generated.
```
