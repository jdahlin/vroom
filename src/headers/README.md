# headers: compiler headers

vcc's own `<arm_neon.h>`, `<arm_acle.h>`, `<arm_fp16.h>`, `<arm_bf16.h>`, `<arm_sve.h>`, `<arm_sme.h>` and `<stdatomic.h>`, installed for compiled programs (`VCC_INCDIR`). `vtest --gen intrinsics` writes `arm_neon.h` and `arm_acle.h` from `arm-intrinsics.txt`, and `x86/` from `x86-intrinsics.txt`; each table says its format.  A new intrinsic is a row there and `vtest --gen intrinsics`; `vtest arm-headers` and `vtest x86-headers` call each one.

- arm64: Advanced SIMD to Armv8.7 (half precision, bfloat16, dot products, matrix multiplication, complex numbers, SHA-3, SM3, SM4) and ACLE.  Missing: 8-bit floating point, `vluti`, `vldap1`/`vstl1`, `famin`/`famax`, and all of a big-endian arm64.  The plain ones (arithmetic, logic, comparisons, shifts by a constant, lanes) are operators, which the optimizer knows.  The others are one instruction in an asm statement, which it moves and shares but does not look into.
- arm64's macros: `__ARM_FEATURE_*` says what `-march=` and `-mcpu=` allow *and* these headers or the assembler have (`a64_macros`, `src/vroom/predefined-macros.cpp`).  SVE and SME are never claimed: `<arm_sve.h>` and `<arm_sme.h>` are a small part, and a program that sees the macro would take code that does not compile.  The same holds for RNG, MOPS, LS64, GCS, CSSC and what came from Armv9.5 on; whoever adds the functions adds the row.
- `x86/`: SSE to AVX2, FMA and BMI; AVX-512 and MMX's `__m64` intrinsics are missing.  `cpuid.h` and `mm_malloc.h` are written by hand.

`freestanding/` and `x86/` serve Windows x64, and `freestanding/` macOS, in place of clang's resource directory.

On Linux the driver still takes the other compiler headers (`stddef.h`, `immintrin.h`, ...) from an installed clang or GCC.  `freestanding/` and `x86/` are ready to replace them (doc/PLAN-own-toolchain.md): `vtest own-toolchain` compiles with it, and each header of libc and libc++ alone.  What libc asks of these headers:

- `<stddef.h>` gives single names when `__need_size_t`, `__need_NULL`, ... are defined, `<stdarg.h>` `__gnuc_va_list` alone for `__need___va_list`.
- `<limits.h>` reads libc's first, for `PATH_MAX` and POSIX's; `_GCC_LIMITS_H_` keeps glibc's from coming back.
- `<stdint.h>` of a hosted program is libc's.
- `<unwind.h>` is written from the Itanium C++ ABI and the Linux Standard Base.

`cxx/` is vroom's own C++ standard library, `-stdlib=vroom` (`cxx/README.md`).
