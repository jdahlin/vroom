# headers: compiler headers

vcc's own `<arm_neon.h>`, `<arm_acle.h>`, `<arm_sve.h>`, `<arm_sme.h>` and `<stdatomic.h>`, installed for compiled programs (`VCC_INCDIR`). `x86/` is generated from `x86-intrinsics.txt` by `vtest --gen x86-headers`, but for `cpuid.h` and `mm_malloc.h`, which are written by hand: SSE to AVX2, FMA and BMI (AVX-512 and MMX's `__m64` intrinsics are missing); `vtest x86-headers` calls each intrinsic. `freestanding/` and `x86/` serve Windows x64, and `freestanding/` macOS, in place of clang's resource directory.

On Linux the driver still takes the other compiler headers (`stddef.h`, `immintrin.h`, ...) from an installed clang or GCC.  `freestanding/` and `x86/` are ready to replace them (doc/PLAN-own-toolchain.md): `vtest own-toolchain` compiles with it, and each header of libc and libc++ alone.  What libc asks of these headers:

- `<stddef.h>` gives single names when `__need_size_t`, `__need_NULL`, ... are defined, `<stdarg.h>` `__gnuc_va_list` alone for `__need___va_list`.
- `<limits.h>` reads libc's first, for `PATH_MAX` and POSIX's; `_GCC_LIMITS_H_` keeps glibc's from coming back.
- `<stdint.h>` of a hosted program is libc's.
- `<unwind.h>` is written from the Itanium C++ ABI and the Linux Standard Base.
