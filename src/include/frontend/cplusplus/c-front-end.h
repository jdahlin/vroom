/*
 * c-front-end.h: the C front end's headers that the C++ front end lowers to
 * and shares, written in C's style, read with -Wold-style-cast off (as
 * c-headers.h).
 */
#ifndef VCC_FRONTEND_CPLUSPLUS_C_FRONT_END_H
#define VCC_FRONTEND_CPLUSPLUS_C_FRONT_END_H

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wold-style-cast"
#include "frontend/c/ast-builder.h"
#include "frontend/c/cc.h"
#include "frontend/pp/pp.h"

namespace cplusplus
{
/* cc.h's AST_QUALIFIED_TYPE_UNQUALIFIED, which expands to a C-style cast */
inline constexpr cc::ast_qualified_type
ast_unqualified_type(cc::ast_qualified_type t)
{
    return AST_QUALIFIED_TYPE_UNQUALIFIED(t);
}
} // namespace cplusplus
#pragma GCC diagnostic pop

#endif
