/*
 * itanium-demangle.h: a symbol's name in C++, from its Itanium mangling
 * ([abi:mangling]), spelled as LLVM's demangler does ("ns::f(int, char**)"),
 * which is what the extern "C++" patterns of a version script are matched
 * against.
 */
#ifndef VCC_COMMON_ITANIUM_DEMANGLE_H
#define VCC_COMMON_ITANIUM_DEMANGLE_H

#include "common/buffer.h"

namespace common
{

/* the working storage, kept from one symbol to the next */
struct ItaniumDemangler;
ItaniumDemangler *itanium_demangler_new();
void itanium_demangler_free(ItaniumDemangler *demangler);

/* Appends the demangled name of `symbol` to `out`; false, with nothing
   appended, for one that is no C++ name or has a form that is not known here:
   an expression other than a literal, a requires-clause, a name in a module. */
bool itanium_demangle(ItaniumDemangler *demangler, const char *symbol,
                      Buffer *out);

} // namespace common

#endif
