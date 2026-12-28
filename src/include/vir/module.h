/* vir/module.h: vir, for a header that other #includes may follow.  clang and v++ import the module; GCC refuses the
   definitions of a header that the module has read too when they come after the import, so it and MSVC read vir's
   headers.  A source file has `import vir;` itself, after its last #include. */
#ifndef VCC_VIR_MODULE_H
#define VCC_VIR_MODULE_H

#if defined(VCC_VIR_ALL_H)
/* (read already) */
#elif defined(__clang__)
import vir;
#else
#include "vir/all.h"
#endif

#endif
