/*
 * literal-type.h: [basic.types]/10, whether a type is a literal type.
 */
#pragma once

namespace cplusplus::sema
{

bool is_literal(Type type);

} // namespace cplusplus::sema
