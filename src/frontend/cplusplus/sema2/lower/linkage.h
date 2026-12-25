/*
 * linkage.h: [basic.link], as symbols: whether an entity's symbol is of
 * this object file alone.
 */
#pragma once

#include "../model/declaration.h"

namespace cplusplus::sema2
{

/* `entity` can be named in this translation unit alone: declared with
   internal linkage, a member of an unnamed namespace, or ([basic.link]/8:
   a type without linkage is used only by an entity "not odr-used or ...
   defined in the same translation unit") a function, variable or
   specialization whose type or arguments name such a type */
bool has_local_symbol(Declaration entity);

/* whether `type` is, or is made of, a type of this translation unit alone */
bool names_local_type(Type type);
/* [impl.clang]: the N of $_N, of an unnamed class or enumeration or of a
   closure type unique to the translation unit, taken when first asked: its
   number among all the unit's, but that of one in a function, which is its
   number among the function's */
uint32_t unit_local_number(const Context &context, Declaration entity);

} // namespace cplusplus::sema2
