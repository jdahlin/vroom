/*
 * encodable.h: [abi:expressions]: the expressions the mangler
 * encodes as a dependent template argument of a function template's
 * signature (lower/mangling.cpp, Mangler::expression): a template
 * parameter, an integer, character or boolean literal, an implicit
 * conversion of one (not encoded: clang writes none), and the built-in
 * unary, binary, logical and conditional operators over them.  The
 * analysis refuses any other in a signature (DeclarationRules::
 * function_template_alone), so lowering never meets one.
 *
 * A constraint ([temp.constr.decl]) adds clang's: a concept-id, a
 * sizeof of a type, a type trait, and the logical operators over values
 * of no dependent type.
 */
#pragma once

#include "context.h"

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

/* a constraint-expression the mangler encodes (Mangler::constraint) */
inline bool encodable_constraint(const Context &context, Expression e)
{
    switch (e.kind()) {
    case ExpressionKind::VariableTemplateId:
        /* (its dependent non-type arguments too) */
        for (TemplateArgument argument :
             context.specialization(e.written_variable()).arguments())
            if (argument.kind == TemplateArgumentKind::Expression &&
                !encodable_expression(context.expression(*argument.dependent)))
                return false;
        return true;
    case ExpressionKind::TypeTrait:
        return true;
    case ExpressionKind::SizeOf:
        return !e.measures_alignment() && !e.measured_operand();
    case ExpressionKind::Literal:
    case ExpressionKind::TemplateParameterValue:
        return encodable_expression(e);
    case ExpressionKind::Conversion:
        return e.written_cast() == WrittenCast::Implicit &&
               encodable_constraint(context, e.operand());
    case ExpressionKind::Logical:
        return encodable_constraint(context, e.left()) &&
               encodable_constraint(context, e.right());
    case ExpressionKind::Binary:
    case ExpressionKind::Unary:
        break;
    case ExpressionKind::Dependent:
        if (e.dependent_form() != DependentForm::Binary &&
            e.dependent_form() != DependentForm::Unary &&
            e.dependent_form() != DependentForm::Logical)
            return false;
        break;
    default:
        return false;
    }
    uint32_t encodable = 0;
    for (Expression operand : e.operands())
        encodable +=
            static_cast<uint32_t>(encodable_constraint(context, operand));
    return encodable == e.operand_count();
}

} // namespace cplusplus::sema2
