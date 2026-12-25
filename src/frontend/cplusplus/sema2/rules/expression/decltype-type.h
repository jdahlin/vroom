/*
 * decltype-type.h: [dcl.type.decltype]/1, the type decltype(E) names,
 * which decltype-specifiers, compound requirements
 * ([expr.prim.req.compound]/1) and their substitution ask.
 */
#pragma once

#include "../../context/context.h"

namespace cplusplus::sema2
{

/* /1.4-/1.6: T&& of an xvalue, T& of an lvalue, else T: decltype((E)) */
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

/* (a pack's name in an expansion's pattern: of the pattern's type) */
inline Type element_type(Type declared)
{
    if (auto pattern = declared.as_pack_expansion())
        return *pattern;
    return declared;
}

/* /1.3: "if E is an unparenthesized id-expression or an unparenthesized
   class member access, decltype(E) is the type of the entity named by E",
   else as above (`parenthesized`: as written, which a substituted E does
   not keep) */
inline Type decltype_of_operand(Context &context, Expression e,
                                bool parenthesized)
{
    if (parenthesized)
        return decltype_of_expression(context, e);
    switch (e.kind()) {
    case ExpressionKind::Name:
        if (auto variable = e.named().as_variable()) {
            /* ("naming a non-type template-parameter ... the type of the
               template-parameter", not its template parameter object's) */
            if (variable->parameter_object())
                return variable->type().unqualified();
            return element_type(variable->type());
        }
        return e.type();
    case ExpressionKind::Enumerator:
        return e.type();
    case ExpressionKind::TemplateParameterValue:
        if (e.names_reference_parameter())
            return context.reference_to(e.type(), true);
        return e.type().unqualified();
    case ExpressionKind::Member:
        return element_type(e.accessed_member().type());
    default:
        return decltype_of_expression(context, e);
    }
}

} // namespace cplusplus::sema2
