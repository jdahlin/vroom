/*
 * linkage.h: [basic.link]: the entities whose symbols are this translation
 * unit's alone.
 */
#pragma once

#include "../context/context.h"

namespace cplusplus::sema2
{

/* whether `d` is named only in this translation unit: of internal linkage,
   a member of such a class or namespace, or a specialization with such an entity in its arguments
   ([impl.clang]: the least linkage of its template and arguments) */
bool unit_local(const Context &context, Declaration d);

} // namespace cplusplus::sema2
