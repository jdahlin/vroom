/*
 * typeof-specifier.cpp: [ext:gnu_typeof] (GCC manual 6.7, Referring to a
 * Type with typeof): the type of an expression, or a type-id itself, as a
 * type-specifier.
 *
 *     gnu-typeof-specifier:
 *         typeof ( expression )
 *         typeof ( type-id )
 *
 * Unlike decltype, an expression's value category does not add a
 * reference.
 */
module;

module cplusplus;

import :internal;
import :context;
import :model;
import :rules_declaration;
import :rules_expression;

extern "C++" {

namespace cplusplus::sema
{

Analysed<Type>
DeclarationRules::typeof_specifier(SyntaxElement written,
                                   Optional<AliasAlignment &> alias)
{
    SyntaxElement operand = syntax::typeof_operand(written);
    if (operand.is(SyntaxKind::TypeId))
        return type_id(operand, false, alias);
    Deeper operand_of(context.within.unevaluated);
    auto e = ExpressionRules(context).expression(operand);
    if (!e)
        return e.failure();
    if (!e->is_prvalue() && designated_bit_field(*e))
        return context.ill_formed(operand, "ext:gnu_typeof",
                                  "invalid application of 'typeof' to "
                                  "bit-field");
    /* (one of a type only the instantiation says) */
    if (e->type() == context.dependent_type())
        return context.type_transformation(TypeTransformation::Typeof,
                                           context.dependent_decltype(*e));
    if (alias) {
        auto carried = expression_alias(context, *e);
        if (!carried)
            return context.not_yet(written, "ext:gnu_attributes",
                                   "typeof of an expression that may be of "
                                   "a typedef-name of another alignment");
        *alias = *carried;
    }
    context.carry_pointer(e->type());
    return e->type();
}

} // namespace cplusplus::sema

} // extern "C++"
