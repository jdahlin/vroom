# headers: compiler headers

vcc's own `<arm_neon.h>`, `<arm_acle.h>`, `<arm_sve.h>`, `<arm_sme.h>` and `<stdatomic.h>`, installed for compiled programs (`VCC_INCDIR`). `freestanding/` and `x86/` serve Windows x64, and `freestanding/` macOS, in place of clang's resource directory.

On Linux the driver still takes the other compiler headers (`stddef.h`, `immintrin.h`, ...) from an installed clang or GCC.  `freestanding/` is ready to replace the language headers among them (doc/PLAN-own-toolchain.md): `vtest own-toolchain` compiles with it, and each header of libc and libc++ alone.  What libc asks of these headers:

- `<stddef.h>` gives single names when `__need_size_t`, `__need_NULL`, ... are defined, `<stdarg.h>` `__gnuc_va_list` alone for `__need___va_list`.
- `<limits.h>` reads libc's first, for `PATH_MAX` and POSIX's; `_GCC_LIMITS_H_` keeps glibc's from coming back.
- `<stdint.h>` of a hosted program is libc's.
- `<unwind.h>` is written from the Itanium C++ ABI and the Linux Standard Base.
