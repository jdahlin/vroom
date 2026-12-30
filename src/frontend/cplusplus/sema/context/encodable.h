/*
 * encodable.h: [abi:mangling]: the types and expressions the mangler
 * encodes in the signature of a function template (lower/mangling.cpp,
 * lower/mangling-expression.cpp).  Lowering refuses a symbol that has
 * any other.
 */
#pragma once

#include "context.h"

namespace cplusplus::sema
{

bool encodable(const Context &context, Type type);
bool encodable(const Context &context, Expression e);

/* [ext:gnu_complex]: 42i, the complex value of two literals no list wrote */
bool is_imaginary_literal(Expression e);

/* whether T{...}'s `list` is all that its symbol has, with no default argument
   of a constructor ([impl.clang]) */
bool written_by_list_alone(const Context &context, Expression e,
                           Expression list);

/* the braced-init-list a new-expression that depends on nothing was written
   with, in a template */
Optional<Expression> new_list(const Context &context, Expression e);

} // namespace cplusplus::sema
