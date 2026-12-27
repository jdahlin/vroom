/*
 * atomic-type.h: [ext:clang_atomic] what an _Atomic type may be made of,
 * for the specifiers that write one and the substitution that makes one.
 */
#pragma once

#include "../../context/context.h"

namespace cplusplus::sema2
{

/* why _Atomic(`value`) is ill-formed (clang's words, `{}` the type), none
   when it is not; a class is completed to ask whether it is trivially
   copyable.  A dependent type is asked again when it is substituted, but
   what its form already shows */
Analysed<Optional<const char *>> atomic_value_fault(Context &context,
                                                    Type value);

} // namespace cplusplus::sema2
