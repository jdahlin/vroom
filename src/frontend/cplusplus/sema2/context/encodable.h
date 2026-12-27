/*
 * encodable.h: [abi:mangling]: the types and expressions the mangler
 * encodes in the signature of a function template (lower/mangling.cpp,
 * lower/mangling-expression.cpp).  Lowering refuses a symbol that has
 * any other.
 */
#pragma once

#include "context.h"

namespace cplusplus::sema2
{

bool encodable(const Context &context, Type type);
bool encodable(const Context &context, Expression e);

} // namespace cplusplus::sema2
