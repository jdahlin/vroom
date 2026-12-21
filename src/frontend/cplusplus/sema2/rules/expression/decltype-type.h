/*
 * decltype-type.h: [dcl.type.decltype]/1.4-/1.6, the type decltype((E))
 * names, which decltype-specifiers and compound requirements
 * ([expr.prim.req.compound]/1) both ask.
 */
#pragma once

#include "../../context/context.h"

namespace cplusplus::sema2
{

/* T&& of an xvalue, T& of an lvalue, else T */
inline Type decltype_of_expression(Context &context, Expression e)
{
    switch (e.category()) {
    case ValueCategory::Xvalue:
        return context.reference_to(e.type(), false);
    case ValueCategory::Lvalue:
        return context.reference_to(e.type(), true);
    case ValueCategory::Prvalue:
        break;
    }
    return e.type();
}

} // namespace cplusplus::sema2
