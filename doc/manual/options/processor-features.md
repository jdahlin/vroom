# Single processor features: `-mavx2` and others

`-mNAME` allows one group of instructions, and `-mno-NAME` forbids it. Use them when [`-march`](march.md) gives too much or too little.

You need them for functions that use a processor's instructions directly:

```cpp
#include <immintrin.h>

__m256i add(__m256i a, __m256i b) { return _mm256_add_epi32(a, b); }
```

```console
$ v++ -c add.cpp
add.cpp:3:44: error: an always_inline function requires the target feature 'avx2', which its caller is compiled without [ext:gnu_attributes]
```

With `-mavx2` it compiles. Common names on x86-64 are `sse4.2`, `popcnt`, `avx`, `avx2`, `fma`, `bmi2`, and `avx512f`. For WebAssembly, `-msimd128` turns on vectors.

A program compiled this way needs a processor that has the feature. To use it only when it's there, leave the option out, mark the one function `__attribute__((target("avx2")))`, and test with `__builtin_cpu_supports("avx2")` before you call it.

If an option belongs to another processor than the one you compile for, you get an error. arm64 has no such options.

The pages on [x86-64](../processors/x86-64.md) and [WebAssembly](../processors/webassembly.md) list all the names.
