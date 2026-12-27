/*
 * literal-type.h: [basic.types]/10, whether a type is a literal type.
 */
#pragma once

#include "../../model/type.h"

namespace cplusplus::sema2
{

bool is_literal(Type type);

} // namespace cplusplus::sema2
