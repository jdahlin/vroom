# headers: compiler headers

vcc's own `<arm_neon.h>`, `<arm_acle.h>`, `<arm_sve.h>`, `<arm_sme.h>` and `<stdatomic.h>`, installed for compiled programs (`VCC_INCDIR`). `freestanding/` and `x86/` serve Windows x64, and `freestanding/` macOS, in place of clang's resource directory.

On Linux the other compiler headers (`stddef.h`, `immintrin.h`, ...) are taken from an installed clang or GCC.
