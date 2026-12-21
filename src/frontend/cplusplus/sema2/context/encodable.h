/*
 * encodable.h: [abi:mangling.expression]: the expressions the mangler
 * encodes as a dependent template argument of a function template's
 * signature (lower/mangling.cpp, Mangler::expression): a template
 * parameter, an integer, character or boolean literal, an implicit
 * conversion of one (not encoded: clang writes none), and the built-in
 * unary, binary, logical and conditional operators over them.  The
 * analysis refuses any other in a signature (DeclarationRules::
 * function_template_alone), so lowering never meets one.
 */
#pragma once

#include "../model/expression.h"

namespace cplusplus::sema2
{

inline bool encodable_expression(Expression e);

/* (each operand encodable: counted) */
inline bool encodable_operands(Expression e)
{
    uint32_t encodable = 0;
    for (Expression operand : e.operands())
        encodable += static_cast<uint32_t>(encodable_expression(operand));
    return encodable == e.operand_count();
}

inline bool encodable_expression(Expression e)
{
    switch (e.kind()) {
    case ExpressionKind::TemplateParameterValue:
        return true;
    case ExpressionKind::Literal:
        return e.literal_category() == LiteralCategory::Integer ||
               e.literal_category() == LiteralCategory::Character ||
               e.literal_category() == LiteralCategory::Boolean;
    case ExpressionKind::Conversion:
        return e.written_cast() == WrittenCast::Implicit &&
               encodable_expression(e.operand());
    case ExpressionKind::Binary:
    case ExpressionKind::Unary:
        return encodable_operands(e);
    case ExpressionKind::Dependent:
        break;
    default:
        return false;
    }
    switch (e.dependent_form()) {
    case DependentForm::Binary:
    case DependentForm::Unary:
    case DependentForm::Logical:
    case DependentForm::Conditional:
        break;
    default:
        return false;
    }
    return encodable_operands(e);
}

} // namespace cplusplus::sema2
